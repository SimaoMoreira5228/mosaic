import MosaicCore.Proofs.ScalarTryFunc
import MosaicCore.BorrowExamples

namespace MosaicCore.ScalarTryExamples

open MosaicCore
open MosaicCore.Examples
open MosaicCore.BorrowExamples

def okShared : Func :=
  func [] [(0, .int 5), (1, .borrow .shared (v 0)),
      (2, .variant Ty.int Ty.int false (.copy (v 0)))]
    (.tryEnum 2 3 (.assign (v 0) (.copy (.deref (v 1)))))
    (.copy (v 0))

def okExclusive : Func :=
  func [] [(0, .int 5), (2, .variant Ty.int Ty.int false (.copy (v 0))),
      (1, .borrow .exclusive (v 0))]
    (.tryEnum 2 3
      (.seq (.assign (.deref (v 1)) (.copy (v 3)))
        (.assign (v 0) (.copy (v 3)))))
    (.copy (v 0))

def errorExclusive : Func :=
  func [] [(0, .int 5), (2, .variant Ty.int Ty.int true (.copy (v 0))),
      (1, .borrow .exclusive (v 0))]
    (.tryEnum 2 3 (.assign (.deref (v 1)) (.int 9)))
    (.copy (v 0))

def errorDefer : Func :=
  func [] [(0, .int 5), (1, .borrow .exclusive (v 0))]
    (.errDeferIn (.assign (v 0) (.int 7))
      (.letIn 2 (.variant Ty.int Ty.int true (.int 5))
        (.tryEnum 2 3 (.assign (.deref (v 1)) (.int 9)))))
    (.copy (v 0))

theorem okShared_fragment : ScalarTryFunc okShared := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem okExclusive_fragment : ScalarTryFunc okExclusive := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem errorExclusive_fragment : ScalarTryFunc errorExclusive := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem errorDefer_fragment : ScalarTryFunc errorDefer := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem okShared_checked : checkFunc [] okShared = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem okExclusive_checked : checkFunc [] okExclusive = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem errorExclusive_checked : checkFunc [] errorExclusive = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem errorDefer_checked : checkFunc [] errorDefer = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem okShared_safe :
    ∀ fuel, match run [] fuel okShared.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_scalar_try [] okShared okShared_fragment okShared_checked

theorem okExclusive_safe :
    ∀ fuel, match run [] fuel okExclusive.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_scalar_try [] okExclusive okExclusive_fragment okExclusive_checked

theorem errorExclusive_safe :
    ∀ fuel, match run [] fuel errorExclusive.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_scalar_try [] errorExclusive errorExclusive_fragment errorExclusive_checked

theorem errorDefer_safe :
    ∀ fuel, match run [] fuel errorDefer.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_scalar_try [] errorDefer errorDefer_fragment errorDefer_checked

theorem okShared_clean (fuel : Nat) :
    execute [] okShared fuel = .clean ∨ execute [] okShared fuel = .outOfFuel :=
  execute_ok_scalar_try [] okShared okShared_fragment okShared_checked fuel

theorem okExclusive_clean (fuel : Nat) :
    execute [] okExclusive fuel = .clean ∨ execute [] okExclusive fuel = .outOfFuel :=
  execute_ok_scalar_try [] okExclusive okExclusive_fragment okExclusive_checked fuel

theorem errorExclusive_clean (fuel : Nat) :
    execute [] errorExclusive fuel = .clean ∨
      execute [] errorExclusive fuel = .outOfFuel :=
  execute_ok_scalar_try [] errorExclusive errorExclusive_fragment errorExclusive_checked fuel

theorem errorDefer_clean (fuel : Nat) :
    execute [] errorDefer fuel = .clean ∨ execute [] errorDefer fuel = .outOfFuel :=
  execute_ok_scalar_try [] errorDefer errorDefer_fragment errorDefer_checked fuel

#guard verdictOk (execute [] okShared)
#guard verdictOk (execute [] okExclusive)
#guard verdictOk (execute [] errorExclusive)
#guard verdictOk (execute [] errorDefer)

end MosaicCore.ScalarTryExamples
