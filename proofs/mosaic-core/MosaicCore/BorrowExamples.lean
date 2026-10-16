import MosaicCore.Examples
import MosaicCore.Proofs.Verdict

namespace MosaicCore.BorrowExamples

open MosaicCore.Examples

def readTwoSig : Sig :=
  { hasSelf := false, params := [Ty.sharedRef Ty.int, Ty.sharedRef Ty.int], ret := .unit }

def writeReadSig : Sig :=
  { hasSelf := false, params := [Ty.mutRef Ty.int, Ty.sharedRef Ty.int], ret := .unit }

def readIntSig : Sig :=
  { hasSelf := false, params := [Ty.sharedRef Ty.int, Ty.int], ret := .unit }

def writeIntSig : Sig :=
  { hasSelf := false, params := [Ty.mutRef Ty.int, Ty.int], ret := .unit }

def writeBoxSig : Sig :=
  { hasSelf := false, params := [Ty.mutRef Ty.int, Ty.box Ty.int], ret := .unit }

def borrowSigs : List Sig :=
  [popSig, readTwoSig, writeReadSig, readIntSig, writeIntSig, writeBoxSig]

def popTwice : Func :=
  func [] [(0, newVec), (1, .call 0 [.borrow .exclusive (v 0)]),
    (2, .call 0 [.borrow .exclusive (v 0)])] .skip

def sharedTwice : Func :=
  func [] [(0, .int 1), (1, .call 1 [.borrow .shared (v 0), .borrow .shared (v 0)])] .skip

def disjointFields : Func :=
  func [] [(0, .pair (.int 1) (.int 2)),
    (1, .call 2 [.borrow .exclusive (.fst (v 0)), .borrow .shared (.snd (v 0))])] .skip

def writeAndRead : Func :=
  func [] [(0, .int 1), (1, .call 2 [.borrow .exclusive (v 0), .borrow .shared (v 0)])] .skip

def readAfterWrite : Func :=
  func [] [(0, .int 1), (1, .call 4 [.borrow .exclusive (v 0), .copy (v 0)])] .skip

def readBesideRead : Func :=
  func [] [(0, .int 1), (1, .call 3 [.borrow .shared (v 0), .copy (v 0)])] .skip

def writeBesideMove : Func :=
  func [] [(0, .int 1), (1, .alloc (.int 2)),
    (2, .call 5 [.borrow .exclusive (v 0), .move (v 1)])] .skip

def writeBesideMoveOfBorrowed : Func :=
  func [] [(0, .alloc (.int 1)), (1, .call 5 [.borrow .exclusive (v 0), .move (v 0)])] .skip

def runsClean (f : Func) : Bool :=
  match execute borrowSigs f with
  | .clean => true
  | _ => false

def staysStuck (f : Func) : Bool :=
  match execute borrowSigs f with
  | .stuck => true
  | _ => false

#guard check ⟨borrowSigs, [popTwice]⟩ && runsClean popTwice
#guard check ⟨borrowSigs, [sharedTwice]⟩ && runsClean sharedTwice
#guard check ⟨borrowSigs, [disjointFields]⟩ && runsClean disjointFields
#guard !check ⟨borrowSigs, [writeAndRead]⟩ && staysStuck writeAndRead
#guard !check ⟨borrowSigs, [readAfterWrite]⟩ && staysStuck readAfterWrite
#guard check ⟨borrowSigs, [readBesideRead]⟩ && runsClean readBesideRead
#guard check ⟨borrowSigs, [writeBesideMove]⟩ && runsClean writeBesideMove
#guard !check ⟨borrowSigs, [writeBesideMoveOfBorrowed]⟩ && staysStuck writeBesideMoveOfBorrowed

def accepts (sigs : List Sig) (f : Func) : Bool :=
  match checkFunc sigs f with
  | .ok _ => true
  | .error _ => false

theorem checkFunc_of_accepts {sigs : List Sig} {f : Func} (h : accepts sigs f = true) :
    checkFunc sigs f = .ok () := by
  unfold accepts at h
  cases hc : checkFunc sigs f with
  | error e => simp [hc] at h
  | ok u => cases u; rfl

theorem popTwice_fragment : ArgBorrowFree borrowSigs popTwice := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem disjointFields_fragment : ArgBorrowFree borrowSigs disjointFields := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem readBesideRead_fragment : ArgBorrowFree borrowSigs readBesideRead := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem writeBesideMove_fragment : ArgBorrowFree borrowSigs writeBesideMove := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem readBesideRead_safe (fuel : Nat) :
    match run borrowSigs fuel readBesideRead.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_args borrowSigs readBesideRead readBesideRead_fragment
    (checkFunc_of_accepts (by decide +kernel)) fuel

theorem writeBesideMove_safe (fuel : Nat) :
    match run borrowSigs fuel writeBesideMove.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_args borrowSigs writeBesideMove writeBesideMove_fragment
    (checkFunc_of_accepts (by decide +kernel)) fuel

theorem popTwice_safe (fuel : Nat) :
    match run borrowSigs fuel popTwice.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_args borrowSigs popTwice popTwice_fragment (checkFunc_of_accepts (by decide +kernel)) fuel

theorem disjointFields_safe (fuel : Nat) :
    match run borrowSigs fuel disjointFields.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_args borrowSigs disjointFields disjointFields_fragment (checkFunc_of_accepts (by decide +kernel)) fuel

end MosaicCore.BorrowExamples
