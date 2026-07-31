import MosaicCore.Harness

namespace MosaicCore.Examples

def v (x : Var) : Place := Place.var x

def vecTy : Ty := Ty.box (Ty.pair (Ty.box Ty.int) (Ty.box Ty.int))

def newVec : Expr := .alloc (.pair (.alloc (.int 1)) (.alloc (.int 2)))

def popSig : Sig := { hasSelf := true, params := [Ty.mutRef vecTy], ret := .fresh }

def firstSig : Sig := { hasSelf := true, params := [Ty.sharedRef vecTy], ret := .view }

def wrapTy : Ty := Ty.pair (Ty.sharedRef Ty.int) Ty.int

def wrapSig : Sig := { hasSelf := true, params := [wrapTy], ret := .view }

def closeSig : Sig := { hasSelf := false, params := [Ty.lin], ret := .unit }

def sigs : List Sig := [popSig, firstSig, wrapSig, closeSig]

def func (params : List (Var × Ty)) (locals : List (Var × Expr)) (body : Stmt)
    (result : Expr := .unit) : Func :=
  { params, locals, body, result }

def verdict (f : Func) : String :=
  match checkResult ⟨sigs, [f]⟩ with
  | .error e => s!"rejected {repr e}"
  | .ok _ => s!"accepted, runs {repr (execute sigs f)}"

def useAfterMove : Func :=
  func [] [(0, .alloc (.int 1)), (1, .move (v 0)), (2, .move (v 0))] .skip

def moveThenReassign : Func :=
  func [] [(0, .alloc (.int 1)), (1, .move (v 0))] (.assign (v 0) (.alloc (.int 7)))

def sharedMutConflict : Func :=
  func [] [(0, .int 1), (1, .borrow .shared (v 0)), (2, .borrow .exclusive (v 0))]
    .skip (.copy (.deref (v 1)))

def sharedMutNonLexical : Func :=
  func [] [(0, .int 1), (1, .borrow .shared (v 0)), (2, .copy (.deref (v 1))),
    (3, .borrow .exclusive (v 0))]
    (.assign (.deref (v 3)) (.int 5))

def returnLocalView : Func :=
  func [] [(0, .int 1)] .skip (.borrow .shared (v 0))

def returnParamView : Func :=
  func [(0, Ty.sharedRef Ty.int)] [] .skip (.copy (v 0))

def returnWrappedLocalView : Func :=
  func [] [(0, .int 1)] .skip (.pair (.borrow .shared (v 0)) (.int 3))

def vecPopWhileViewLive : Func :=
  func [] [(0, newVec), (1, .borrow .shared (v 0)),
    (2, .call 1 [.copy (v 1)]), (3, .borrow .exclusive (v 0)),
    (4, .call 0 [.move (v 3)]), (5, .int 0)]
    (.assign (v 5) (.copy (v 2)))

def vecPopAfterViewDead : Func :=
  func [] [(0, newVec), (1, .borrow .shared (v 0)),
    (2, .call 1 [.copy (v 1)]), (3, .copy (v 2)),
    (4, .borrow .exclusive (v 0)), (5, .call 0 [.move (v 4)])]
    .skip

def vecMoveElement : Func :=
  func [(0, Ty.mutRef vecTy)] [(1, .move (.deref (.fst (.deref (v 0)))))] .skip

def viewThroughCall : Func :=
  func [] [(0, .int 1), (1, .pair (.borrow .shared (v 0)) (.int 0)),
    (2, .call 2 [.move (v 1)]), (3, .borrow .exclusive (v 0))]
    (.assign (.deref (v 3)) (.int 9))

def viewThroughCallLiveUse : Func :=
  func [] [(0, .int 1), (1, .pair (.borrow .shared (v 0)) (.int 0)),
    (2, .call 2 [.move (v 1)]), (3, .borrow .exclusive (v 0)),
    (4, .int 0)]
    (.seq (.assign (.deref (v 3)) (.int 9)) (.assign (v 4) (.copy (.snd (v 2)))))

def linearConsumed : Func :=
  func [] [(0, .openResource)] (.consume (v 0))

def linearLeaked : Func :=
  func [] [(0, .openResource)] .skip

def linearOneBranch : Func :=
  func [] [(0, .openResource), (1, .int 1)] (.cond (v 1) (.consume (v 0)) .skip)

def moveInOneBranch : Func :=
  func [] [(0, .alloc (.int 1)), (1, .int 1), (2, .alloc (.int 0))]
    (.cond (v 1) (.assign (v 2) (.move (v 0))) .skip)

def assignDropsOld : Func :=
  func [] [(0, .alloc (.alloc (.int 1)))] (.assign (v 0) (.alloc (.alloc (.int 2))))

def loopedAllocation : Func :=
  func [] [(0, .alloc (.int 1))]
    (.repeatN 3 (.assign (v 0) (.alloc (.int 2))))

#eval verdict useAfterMove
#eval verdict moveThenReassign
#eval verdict sharedMutConflict
#eval verdict sharedMutNonLexical
#eval verdict returnLocalView
#eval verdict returnParamView
#eval verdict returnWrappedLocalView
#eval verdict vecPopWhileViewLive
#eval verdict vecPopAfterViewDead
#eval verdict vecMoveElement
#eval verdict viewThroughCall
#eval verdict viewThroughCallLiveUse
#eval verdict linearConsumed
#eval verdict linearLeaked
#eval verdict linearOneBranch
#eval verdict moveInOneBranch
#eval verdict assignDropsOld
#eval verdict loopedAllocation

def unchecked (f : Func) : String :=
  s!"{repr (execute sigs f)}"

#eval [unchecked useAfterMove, unchecked sharedMutConflict, unchecked returnLocalView,
  unchecked returnWrappedLocalView, unchecked vecPopWhileViewLive, unchecked viewThroughCallLiveUse,
  unchecked linearLeaked, unchecked linearOneBranch]

end MosaicCore.Examples
