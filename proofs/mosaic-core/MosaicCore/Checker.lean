import MosaicCore.Static

namespace MosaicCore

structure Typed where
  ty : Ty
  loans : List Loan
  state : AState

def requireAvail (σ : AState) (x : Var) : Except Err Unit :=
  match σ.lookup x with
  | some i =>
    match i.init with
    | .avail => pure ()
    | _ => throw Err.useAfterMove
  | none => throw Err.unbound

def requireFree (σ : AState) (live : List Var) (held : List Loan) (access : Mode)
    (info : PInfo) : Except Err Unit :=
  require (!loansConflict σ live held access info.locs
      (if info.direct then none else some info.root)) Err.borrowConflict

def loansFor (ty : Ty) (loans : List Loan) : List Loan :=
  if ty.hasBorrow then loans else []

def wholeVar : Place → Except Err Var
  | .var x => pure x
  | _ => throw Err.partialMove

mutual

def checkExpr (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) :
    Expr → Except Err Typed
  | .unit => pure ⟨Ty.unit, [], σ⟩
  | .int _ => pure ⟨Ty.int, [], σ⟩
  | .openResource => pure ⟨Ty.lin, [], σ⟩
  | .copy p => do
    let info ← analyze σ p
    requireAvail σ info.root
    require info.ty.isCopy Err.type
    requireFree σ live held Mode.shared info
    let loans := if info.direct then loansFor info.ty (σ.loansOf info.root) else []
    pure ⟨info.ty, loans, σ⟩
  | .move p => do
    let x ← wholeVar p
    let info ← analyze σ p
    requireAvail σ x
    requireFree σ live held Mode.exclusive info
    let loans := σ.loansOf x
    pure ⟨info.ty, loans, σ.update x fun i => { i with init := Init.moved, loans := [] }⟩
  | .borrow mode p => do
    let info ← analyze σ p
    requireAvail σ info.root
    require (info.ty.wellFormed && !info.ty.hasBorrow) Err.type
    require (!(mode == Mode.exclusive && !info.writable)) Err.notMutable
    requireFree σ live held mode info
    let loans := info.locs.map fun l => ({ loc := l, mode := mode } : Loan)
    let ty := match mode with
      | .shared => Ty.sharedRef info.ty
      | .exclusive => Ty.mutRef info.ty
    pure ⟨ty, loans, σ⟩
  | .alloc inner => do
    let t ← checkExpr sigs σ live held inner
    require (!t.ty.hasBorrow) Err.type
    pure ⟨Ty.box t.ty, [], t.state⟩
  | .pair left right => do
    let a ← checkExpr sigs σ (live ++ right.vars) held left
    let b ← checkExpr sigs a.state live (unionLoans held a.loans) right
    require (!loansClash (unionLoans held a.loans) b.loans) Err.borrowConflict
    pure ⟨Ty.pair a.ty b.ty, unionLoans a.loans b.loans, b.state⟩
  | .variant left right tag payload => do
    require (!left.hasBorrow && !right.hasBorrow) Err.type
    require (left.wellFormed && right.wellFormed) Err.type
    let want : Ty := if tag then right else left
    let t ← checkExpr sigs σ live held payload
    require (t.ty == want) Err.type
    require (t.loans.isEmpty) Err.type
    pure ⟨Ty.enum left right, [], t.state⟩
  | .call callee args => do
    let some sig := sigs[callee]? | throw Err.badSignature
    require (sig.params.all Ty.wellFormed) Err.badSignature
    let some resultTy := sig.resultTy | throw Err.badSignature
    require (args.length == sig.params.length) Err.type
    let (loanLists, σ') ← checkArgs sigs σ live held args sig.params
    let loans :=
      match sig.ret, sig.source with
      | .view, some i => (loanLists[i]?).getD []
      | _, _ => []
    pure ⟨resultTy, loansFor resultTy loans, σ'⟩

def checkArgs (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) :
    List Expr → List Ty → Except Err (List (List Loan) × AState)
  | [], [] => pure ([], σ)
  | e :: es, t :: ts => do
    let a ← checkExpr sigs σ (live ++ Expr.listVars es) held e
    require (a.ty == t) Err.type
    require (!loansClash held a.loans) Err.borrowConflict
    let (rest, σ') ← checkArgs sigs a.state live (unionLoans held a.loans) es ts
    pure (a.loans :: rest, σ')
  | _, _ => throw Err.type

end

end MosaicCore
