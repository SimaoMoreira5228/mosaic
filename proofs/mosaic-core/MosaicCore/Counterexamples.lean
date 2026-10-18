import MosaicCore.Examples

namespace MosaicCore.Counterexamples

open Examples

def selfBorrowThenOverwrite : Func :=
  func [] [(0, .int 0), (1, .pair (.alloc (.int 1)) (.borrow .shared (v 0))), (2, .int 0)]
    (.seq (.assign (.snd (v 1)) (.borrow .shared (.deref (.fst (v 1)))))
      (.seq (.assign (.fst (v 1)) (.alloc (.int 9)))
        (.assign (v 2) (.copy (.deref (.snd (v 1)))))))

def reborrowIntoOwnFieldThenOverwrite : Func :=
  func [(0, Ty.pair (Ty.mutRef (Ty.box Ty.int)) (Ty.mutRef Ty.int)), (1, Ty.int)] []
    (.seq (.assign (.snd (v 0)) (.borrow .exclusive (.deref (.deref (.fst (v 0))))))
      (.seq (.assign (.deref (.fst (v 0))) (.alloc (.int 7)))
        (.assign (v 1) (.copy (.deref (.snd (v 0)))))))

def pairCarriesOverlappingLoans : Func :=
  func [(0, Ty.mutRef (Ty.box Ty.int)), (1, Ty.int)]
    [(10, .pair (.borrow .shared (.deref (.deref (v 0)))) (.borrow .shared (v 1))),
     (11, .pair (.move (v 0)) (.copy (.fst (v 10))))]
    (.assign (.deref (.fst (v 11))) (.alloc (.int 3)))
    (.borrow .shared (.deref (.fst (v 11))))

def staysStuck (f : Func) : Bool :=
  match execute sigs f with
  | .stuck => true
  | _ => false

theorem selfBorrowThenOverwrite_rejected :
    staysStuck selfBorrowThenOverwrite = true ∧
      check ⟨sigs, [selfBorrowThenOverwrite]⟩ = false := by
  decide +kernel

theorem reborrowIntoOwnFieldThenOverwrite_rejected :
    staysStuck reborrowIntoOwnFieldThenOverwrite = true ∧
      check ⟨sigs, [reborrowIntoOwnFieldThenOverwrite]⟩ = false := by
  decide +kernel

theorem pairCarriesOverlappingLoans_rejected :
    staysStuck pairCarriesOverlappingLoans = true ∧
      check ⟨sigs, [pairCarriesOverlappingLoans]⟩ = false := by
  decide +kernel

end MosaicCore.Counterexamples
