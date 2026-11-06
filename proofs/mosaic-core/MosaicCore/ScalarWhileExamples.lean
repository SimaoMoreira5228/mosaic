import MosaicCore.Proofs.ScalarWhile
import MosaicCore.BorrowExamples

namespace MosaicCore.ScalarWhileExamples

open MosaicCore
open MosaicCore.Examples
open MosaicCore.BorrowExamples

def scalarWhileShared : Func :=
  func [] [(0, .int 3), (1, .borrow .shared (v 0)), (2, .int 0), (3, .int 1)]
    (.whileLoop (v 3)
      (.seq (.assign (v 2) (.copy (.deref (v 1))))
        (.assign (v 3) (.int 0))))
    (.copy (v 2))

def scalarWhileExclusive : Func :=
  func [] [(0, .int 0), (1, .borrow .exclusive (v 0)), (2, .int 1), (3, .int 0)]
    (.whileLoop (v 2)
      (.seq (.assign (.deref (v 1)) (.int 7))
        (.seq (.assign (v 3) (.copy (.deref (v 1))))
          (.assign (v 2) (.int 0)))))
    (.copy (v 0))


def scalarWhileDefer : Func :=
  func [] [(0, .int 3), (1, .borrow .shared (v 0)), (2, .int 0), (3, .int 1)]
    (.whileLoop (v 3)
      (.deferIn (.assign (v 3) (.int 0))
        (.assign (v 2) (.copy (.deref (v 1))))))
    (.copy (v 2))

theorem scalarWhileShared_checked : checkFunc [] scalarWhileShared = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem scalarWhileShared_fragment : ScalarWhileFunc scalarWhileShared := by
  refine ⟨by decide +kernel, by decide +kernel,
    ⟨3, .seq (.assign (v 2) (.copy (.deref (v 1)))) (.assign (v 3) (.int 0)), rfl,
      by decide +kernel, by decide +kernel⟩, by decide +kernel⟩

theorem scalarWhileShared_safe :
    ∀ fuel, match run [] fuel scalarWhileShared.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_scalar_while [] scalarWhileShared scalarWhileShared_fragment scalarWhileShared_checked

theorem scalarWhileShared_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel scalarWhileShared.start.config = .finished d) :
    (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) :=
  no_leaks_scalar_while [] scalarWhileShared scalarWhileShared_fragment
    scalarWhileShared_checked fuel d hd

theorem scalarWhileShared_clean (fuel : Nat) :
    execute [] scalarWhileShared fuel = .clean ∨
      execute [] scalarWhileShared fuel = .outOfFuel :=
  execute_ok_scalar_while [] scalarWhileShared scalarWhileShared_fragment
    scalarWhileShared_checked fuel


theorem scalarWhileDefer_checked : checkFunc [] scalarWhileDefer = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem scalarWhileDefer_fragment : ScalarWhileFunc scalarWhileDefer := by
  refine ⟨by decide +kernel, by decide +kernel,
    ⟨3, .deferIn (.assign (v 3) (.int 0)) (.assign (v 2) (.copy (.deref (v 1)))),
      rfl, by decide +kernel, by decide +kernel⟩, by decide +kernel⟩

theorem scalarWhileDefer_safe :
    ∀ fuel, match run [] fuel scalarWhileDefer.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_scalar_while [] scalarWhileDefer scalarWhileDefer_fragment scalarWhileDefer_checked

theorem scalarWhileDefer_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel scalarWhileDefer.start.config = .finished d) :
    (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) :=
  no_leaks_scalar_while [] scalarWhileDefer scalarWhileDefer_fragment
    scalarWhileDefer_checked fuel d hd

theorem scalarWhileDefer_clean (fuel : Nat) :
    execute [] scalarWhileDefer fuel = .clean ∨
      execute [] scalarWhileDefer fuel = .outOfFuel :=
  execute_ok_scalar_while [] scalarWhileDefer scalarWhileDefer_fragment
    scalarWhileDefer_checked fuel

theorem scalarWhileExclusive_checked : checkFunc [] scalarWhileExclusive = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem scalarWhileExclusive_fragment : ScalarWhileFunc scalarWhileExclusive := by
  refine ⟨by decide +kernel, by decide +kernel,
    ⟨2, .seq (.assign (.deref (v 1)) (.int 7))
      (.seq (.assign (v 3) (.copy (.deref (v 1)))) (.assign (v 2) (.int 0))),
      rfl, by decide +kernel, by decide +kernel⟩, by decide +kernel⟩

theorem scalarWhileExclusive_safe :
    ∀ fuel, match run [] fuel scalarWhileExclusive.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_scalar_while [] scalarWhileExclusive scalarWhileExclusive_fragment
    scalarWhileExclusive_checked

theorem scalarWhileExclusive_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel scalarWhileExclusive.start.config = .finished d) :
    (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) :=
  no_leaks_scalar_while [] scalarWhileExclusive scalarWhileExclusive_fragment
    scalarWhileExclusive_checked fuel d hd

theorem scalarWhileExclusive_clean (fuel : Nat) :
    execute [] scalarWhileExclusive fuel = .clean ∨
      execute [] scalarWhileExclusive fuel = .outOfFuel :=
  execute_ok_scalar_while [] scalarWhileExclusive scalarWhileExclusive_fragment
    scalarWhileExclusive_checked fuel

#guard verdictOk (execute [] scalarWhileShared)
#guard verdictOk (execute [] scalarWhileExclusive)
#guard verdictOk (execute [] scalarWhileDefer)

end MosaicCore.ScalarWhileExamples
