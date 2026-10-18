import MosaicCore.Syntax

namespace MosaicCore

inductive Err where
  | unbound
  | type
  | useAfterMove
  | partialMove
  | borrowConflict
  | borrowEscape
  | notMutable
  | unconsumed
  | joinMismatch
  | shadowing
  | badSignature
  | misplacedReturn
  deriving DecidableEq, Repr

def require (cond : Bool) (err : Err) : Except Err Unit :=
  if cond then pure () else throw err

inductive Init where
  | uninit
  | avail
  | moved
  | maybe
  deriving DecidableEq, Repr

def Init.join (a b : Init) : Init :=
  if a = b then a
  else
    match a, b with
    | .uninit, .moved => .moved
    | .moved, .uninit => .moved
    | _, _ => .maybe

inductive PStep where
  | fst
  | snd
  | down
  deriving DecidableEq, Repr

inductive Root where
  | frame (x : Var)
  | ext (x : Var)
  deriving DecidableEq, Repr

structure Loc where
  root : Root
  path : List PStep
  deriving DecidableEq, Repr

def Loc.extend (l : Loc) (s : PStep) : Loc :=
  { l with path := l.path ++ [s] }

def Loc.overlaps (a b : Loc) : Bool :=
  a.root == b.root && (a.path.isPrefixOf b.path || b.path.isPrefixOf a.path)

structure Loan where
  loc : Loc
  mode : Mode
  deriving DecidableEq, Repr

structure VarInfo where
  ty : Ty
  init : Init
  loans : List Loan
  deriving DecidableEq, Repr

abbrev AState := List (Var × VarInfo)

def AState.update (σ : AState) (x : Var) (f : VarInfo → VarInfo) : AState :=
  σ.map fun (y, i) => if y = x then (y, f i) else (y, i)

def AState.loansOf (σ : AState) (x : Var) : List Loan :=
  ((σ.lookup x).map (·.loans)).getD []

def unionLoans (a b : List Loan) : List Loan :=
  (a ++ b).eraseDups

def loansConflict (σ : AState) (live : List Var) (held : List Loan) (access : Mode)
    (locs : List Loc) (exempt : Option Var) : Bool :=
  let fromVars := live.flatMap fun y => if some y == exempt then [] else σ.loansOf y
  (fromVars ++ held).any fun l =>
    locs.any (·.overlaps l.loc) && (access == Mode.exclusive || l.mode == Mode.exclusive)

def loansClash (a b : List Loan) : Bool :=
  a.any fun l => b.any fun w =>
    l.loc.overlaps w.loc && (l.mode == Mode.exclusive || w.mode == Mode.exclusive)

structure PInfo where
  ty : Ty
  locs : List Loc
  writable : Bool
  direct : Bool
  root : Var

def analyze (σ : AState) : Place → Except Err PInfo
  | .var x =>
    match σ.lookup x with
    | some i => pure ⟨i.ty, [⟨Root.frame x, []⟩], true, true, x⟩
    | none => throw Err.unbound
  | .fst q => do
    let i ← analyze σ q
    match i.ty with
    | .pair l _ => pure { i with ty := l, locs := i.locs.map (·.extend PStep.fst) }
    | _ => throw Err.type
  | .snd q => do
    let i ← analyze σ q
    match i.ty with
    | .pair _ r => pure { i with ty := r, locs := i.locs.map (·.extend PStep.snd) }
    | _ => throw Err.type
  | .deref q => do
    let i ← analyze σ q
    match i.ty with
    | .box t => pure { i with ty := t, locs := i.locs.map (·.extend PStep.down) }
    | .sharedRef t =>
      let ls := (σ.loansOf i.root).filter (·.mode == Mode.shared)
      require (!ls.isEmpty) Err.unbound
      pure { i with ty := t, locs := ls.map (·.loc), writable := false, direct := false }
    | .mutRef t =>
      let ls := (σ.loansOf i.root).filter (·.mode == Mode.exclusive)
      require (!ls.isEmpty) Err.unbound
      pure { i with ty := t, locs := ls.map (·.loc), direct := false }
    | _ => throw Err.type

end MosaicCore
