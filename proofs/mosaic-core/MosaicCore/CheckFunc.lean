import MosaicCore.CheckStmt

namespace MosaicCore

def paramEntry (x : Var) (ty : Ty) : VarInfo :=
  { ty := ty
    init := Init.avail
    loans := ty.borrowModes.map fun m => ({ loc := ⟨Root.ext x, []⟩, mode := m } : Loan) }

def bindParam (σ : AState) (param : Var × Ty) : Except Err AState := do
  if (σ.lookup param.1).isSome then throw Err.shadowing
  unless param.2.wellFormed do throw Err.type
  pure ((param.1, paramEntry param.1 param.2) :: σ)

def bindCheckParams (params : List (Var × Ty)) : Except Err AState :=
  params.foldlM bindParam []

def bindLocals (sigs : List Sig) (laterVars : List Var) :
    List (Var × Expr) → AState → Except Err AState
  | [], σ => pure σ
  | (x, e) :: rest, σ => do
    if (σ.lookup x).isSome then throw Err.shadowing
    let live := (rest.flatMap fun (_, e') => e'.vars) ++ laterVars
    let t ← checkExpr sigs σ live [] e
    let entry : VarInfo := ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩
    bindLocals sigs laterVars rest ((x, entry) :: t.state)

def Loan.isExternal (l : Loan) : Bool :=
  match l.loc.root with
  | .ext _ => true
  | .frame _ => false

def exitAll (σ : AState) (ghost : List Loan) : List Var → Except Err AState
  | [] => pure σ
  | x :: rest => do
    let σ' ← exitVar σ [] ghost x
    exitAll σ' ghost rest

def checkFunc (sigs : List Sig) (f : Func) : Except Err Unit := do
  let σ0 ← bindCheckParams f.params
  let σ1 ← bindLocals sigs (f.body.vars ++ f.result.vars) f.locals σ0
  let σ2 ← checkStmt sigs σ1 f.result.vars f.body
  let r ← checkExpr sigs σ2 [] [] f.result
  unless r.loans.all Loan.isExternal do throw Err.borrowEscape
  let _ ← exitAll r.state r.loans (r.state.map Prod.fst)
  pure ()

def checkResult (p : Program) : Except Err Unit :=
  p.funcs.forM (checkFunc p.sigs)

def check (p : Program) : Bool :=
  match checkResult p with
  | .ok _ => true
  | .error _ => false

end MosaicCore
