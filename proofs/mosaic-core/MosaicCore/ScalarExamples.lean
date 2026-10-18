import MosaicCore.BorrowExamples
import MosaicCore.Proofs.ScalarSafety

namespace MosaicCore.ScalarExamples

open Examples
open BorrowExamples

def shared : Func :=
  func [] [(0, .int 7), (1, .borrow .shared (v 0)), (2, .copy (v 1))]
    .skip (.int 0)

def exclusiveRead : Func :=
  func [] [(0, .int 7), (1, .borrow .exclusive (v 0))]
    .skip (.copy (.deref (v 1)))

def sharedReborrow : Func :=
  func [] [(0, .int 7), (1, .borrow .exclusive (v 0)),
    (2, .borrow .shared (.deref (v 1)))]
    .skip (.copy (.deref (v 2)))

def exclusiveReborrow : Func :=
  func [] [(0, .int 7), (1, .borrow .exclusive (v 0)),
    (2, .borrow .exclusive (.deref (v 1)))]
    .skip (.copy (.deref (v 2)))

def exclusiveWrite : Func :=
  func [] [(0, .int 7), (1, .borrow .exclusive (v 0))]
    (.assign (.deref (v 1)) (.int 9)) (.copy (v 0))

def reborrowWrite : Func :=
  func [] [(0, .int 7), (1, .borrow .exclusive (v 0)),
    (2, .borrow .exclusive (.deref (v 1)))]
    (.assign (.deref (v 2)) (.int 9)) (.int 0)

theorem exclusive_write_fragment : ScalarFunc exclusiveWrite := by
  refine ⟨by decide, by decide, by decide, by decide⟩

theorem reborrow_write_fragment : ScalarFunc reborrowWrite := by
  refine ⟨by decide, by decide, by decide, by decide⟩

theorem exclusive_write_checked : checkFunc [] exclusiveWrite = .ok () := by
  exact checkFunc_of_accepts (by decide +kernel)

theorem reborrow_write_checked : checkFunc [] reborrowWrite = .ok () := by
  exact checkFunc_of_accepts (by decide +kernel)

theorem shared_fragment : ScalarFunc shared := by
  refine ⟨by decide, by decide, by decide, by decide⟩

theorem exclusive_read_fragment : ScalarFunc exclusiveRead := by
  refine ⟨by decide, by decide, by decide, by decide⟩

theorem shared_reborrow_fragment : ScalarFunc sharedReborrow := by
  refine ⟨by decide, by decide, by decide, by decide⟩

theorem exclusive_reborrow_fragment : ScalarFunc exclusiveReborrow := by
  refine ⟨by decide, by decide, by decide, by decide⟩

theorem shared_checked : checkFunc [] shared = .ok () := by
  exact checkFunc_of_accepts (by decide +kernel)

theorem exclusive_read_checked : checkFunc [] exclusiveRead = .ok () := by
  exact checkFunc_of_accepts (by decide +kernel)

theorem shared_reborrow_checked : checkFunc [] sharedReborrow = .ok () := by
  exact checkFunc_of_accepts (by decide +kernel)

theorem exclusive_reborrow_checked : checkFunc [] exclusiveReborrow = .ok () := by
  exact checkFunc_of_accepts (by decide +kernel)

end MosaicCore.ScalarExamples
