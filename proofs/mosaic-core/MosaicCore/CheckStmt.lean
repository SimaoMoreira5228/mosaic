import MosaicCore.Checker

namespace MosaicCore

def exitVar (σ : AState) (live : List Var) (ghost : List Loan) (x : Var) :
    Except Err AState := do
  let some info := σ.lookup x | throw Err.unbound
  match info.init with
  | .avail | .maybe => if info.ty.hasLinear then throw Err.unconsumed
  | _ => pure ()
  let site := [({ root := Root.frame x, path := [] } : Loc)]
  if loansConflict σ [] ghost Mode.exclusive site none then throw Err.borrowEscape
  if loansConflict σ live [] Mode.exclusive site none then throw Err.borrowConflict
  pure (σ.filter fun (y, _) => y != x)

def joinInfo (a b : VarInfo) : Except Err VarInfo := do
  unless a.ty == b.ty do throw Err.type
  let disagree := (a.init == Init.avail) != (b.init == Init.avail)
  if a.ty.hasLinear && (disagree || a.init == Init.maybe || b.init == Init.maybe) then
    throw Err.joinMismatch
  pure { ty := a.ty, init := a.init.join b.init, loans := unionLoans a.loans b.loans }

def joinStates : AState → AState → Except Err AState
  | [], [] => pure []
  | (x, a) :: as, (y, b) :: bs => do
    unless x == y do throw Err.type
    let i ← joinInfo a b
    let rest ← joinStates as bs
    pure ((x, i) :: rest)
  | _, _ => throw Err.type

def checkAssign (sigs : List Sig) (σ : AState) (live : List Var) (target : Place)
    (value : Expr) : Except Err AState := do
  let t ← checkExpr sigs σ (target.root :: live) [] value
  let info ← analyze t.state target
  unless info.ty == t.ty do throw Err.type
  unless info.writable do throw Err.notMutable
  let some current := t.state.lookup info.root | throw Err.unbound
  requireFree t.state live t.loans Mode.exclusive info
  match target with
  | .var x =>
    match current.init with
    | .avail | .maybe => if info.ty.hasLinear then throw Err.unconsumed
    | _ => pure ()
    pure (t.state.update x fun i =>
      { i with init := Init.avail, loans := loansFor info.ty t.loans })
  | _ =>
    requireAvail t.state info.root
    if info.ty.hasLinear then throw Err.unconsumed
    if info.direct then
      let stored := loansFor info.ty t.loans
      if loansClash stored current.loans then throw Err.borrowConflict
      pure (t.state.update info.root fun i =>
        { i with loans := unionLoans i.loans stored })
    else
      pure t.state

def checkStmt (sigs : List Sig) (σ : AState) (live : List Var) :
    Stmt → Except Err AState
  | .skip => pure σ
  | .seq first second => do
    let σ1 ← checkStmt sigs σ (second.vars ++ live) first
    checkStmt sigs σ1 live second
  | .letIn x init body => do
    if (σ.lookup x).isSome then throw Err.shadowing
    let t ← checkExpr sigs σ (body.vars ++ live) [] init
    let entry : VarInfo := ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩
    let σ1 ← checkStmt sigs ((x, entry) :: t.state) live body
    exitVar σ1 live [] x
  | .assign target value => checkAssign sigs σ live target value
  | .cond test thenBranch elseBranch => do
    let info ← analyze σ test
    requireAvail σ info.root
    unless info.ty == Ty.int do throw Err.type
    requireFree σ live [] Mode.shared info
    let a ← checkStmt sigs σ live thenBranch
    let b ← checkStmt sigs σ live elseBranch
    joinStates a b
  | .repeatN 0 _ => pure σ
  | .repeatN (n + 1) body => do
    let σ1 ← checkStmt sigs σ (body.vars ++ live) body
    checkStmt sigs σ1 live (.repeatN n body)
  | .consume target => do
    let x ← wholeVar target
    let info ← analyze σ target
    requireAvail σ x
    unless info.ty.hasLinear do throw Err.type
    requireFree σ live [] Mode.exclusive info
    pure (σ.update x fun i => { i with init := Init.moved, loans := [] })
  | .ret _ => throw Err.misplacedReturn
termination_by s => s.weight
decreasing_by
  all_goals simp_wf
  all_goals simp [Stmt.weight, Nat.add_mul, Nat.mul_add]
  all_goals omega

end MosaicCore
