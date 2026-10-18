import MosaicCore.Checker

namespace MosaicCore

def allLinearMoved (σ : AState) : Bool :=
  σ.all fun (_, i) => !i.ty.hasLinear || (i.init != Init.avail && i.init != Init.maybe)

def exitVar (σ : AState) (live : List Var) (ghost : List Loan) (x : Var) :
    Except Err AState := do
  let some info := σ.lookup x | throw Err.unbound
  require (!(info.init == Init.avail || info.init == Init.maybe) || !info.ty.hasLinear)
    Err.unconsumed
  let site := [({ root := Root.frame x, path := [] } : Loc)]
  require (!loansConflict σ [] ghost Mode.exclusive site none) Err.borrowEscape
  require (!loansConflict σ live [] Mode.exclusive site none) Err.borrowConflict
  pure (σ.filter fun (y, _) => y != x)

def joinInfo (a b : VarInfo) : Except Err VarInfo := do
  require (a.ty == b.ty) Err.type
  let disagree := (a.init == Init.avail) != (b.init == Init.avail)
  require (!(a.ty.hasLinear && (disagree || a.init == Init.maybe || b.init == Init.maybe)))
    Err.joinMismatch
  pure { ty := a.ty, init := a.init.join b.init, loans := unionLoans a.loans b.loans }

def joinStates : AState → AState → Except Err AState
  | [], [] => pure []
  | (x, a) :: as, (y, b) :: bs => do
    require (x == y) Err.type
    let i ← joinInfo a b
    let rest ← joinStates as bs
    pure ((x, i) :: rest)
  | _, _ => throw Err.type

def checkAssign (sigs : List Sig) (σ : AState) (live : List Var) (target : Place)
    (value : Expr) : Except Err AState := do
  let t ← checkExpr sigs σ (target.root :: live) [] value
  let info ← analyze t.state target
  require (info.ty == t.ty) Err.type
  require info.writable Err.notMutable
  let some current := t.state.lookup info.root | throw Err.unbound
  requireFree t.state live t.loans Mode.exclusive info
  match target with
  | .var x =>
    require (!(current.init == Init.avail || current.init == Init.maybe) || !info.ty.hasLinear)
      Err.unconsumed
    pure (t.state.update x fun i =>
      { i with init := Init.avail, loans := loansFor info.ty t.loans })
  | _ =>
    requireAvail t.state info.root
    require (!info.ty.hasLinear) Err.unconsumed
    if info.direct then
      let stored := loansFor info.ty t.loans
      require (!loansClash stored current.loans) Err.borrowConflict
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
    require (σ.lookup x).isNone Err.shadowing
    let t ← checkExpr sigs σ (body.vars ++ live) [] init
    let entry : VarInfo := ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩
    let σ1 ← checkStmt sigs ((x, entry) :: t.state) live body
    exitVar σ1 live [] x
  | .assign target value => checkAssign sigs σ live target value
  | .cond test thenBranch elseBranch => do
    let info ← analyze σ test
    requireAvail σ info.root
    require (info.ty == Ty.int) Err.type
    requireFree σ live [] Mode.shared info
    let a ← checkStmt sigs σ live thenBranch
    let b ← checkStmt sigs σ live elseBranch
    joinStates a b
  | .matchEnum x y left z right => do
    let some i := σ.lookup x | throw Err.unbound
    require (i.init == Init.avail) Err.useAfterMove
    require (!loansConflict σ live [] Mode.exclusive [⟨Root.frame x, []⟩] none) Err.borrowConflict
    match i.ty with
    | .enum lt rt => do
        require (!lt.hasBorrow && !rt.hasBorrow) Err.type
        require (lt.wellFormed && rt.wellFormed) Err.type
        require (lt.isCopy && rt.isCopy) Err.type
        require ((σ.lookup y).isNone && (σ.lookup z).isNone) Err.shadowing
        let σx := σ.update x fun j => { j with init := Init.moved, loans := [] }
        let σL ← checkStmt sigs ((y, ⟨lt, Init.avail, []⟩) :: σx) live left
        let a ← exitVar σL live [] y
        let σR ← checkStmt sigs ((z, ⟨rt, Init.avail, []⟩) :: σx) live right
        let b ← exitVar σR live [] z
        joinStates a b
    | _ => throw Err.type
  | .tryEnum x okVar body => do
    let some i := σ.lookup x | throw Err.unbound
    require (i.init == Init.avail) Err.useAfterMove
    require (!loansConflict σ live [] Mode.exclusive [⟨Root.frame x, []⟩] none)
      Err.borrowConflict
    match i.ty with
    | .enum okTy errTy => do
        require (!okTy.hasBorrow && !errTy.hasBorrow) Err.type
        require (okTy.wellFormed && errTy.wellFormed) Err.type
        require ((okTy.isCopy && errTy.isCopy) = true) Err.type
        require ((σ.lookup okVar).isNone) Err.shadowing
        let σx := σ.update x fun j => { j with init := Init.moved, loans := [] }
        require (allLinearMoved σx) Err.unconsumed
        let σb ← checkStmt sigs ((okVar, ⟨okTy, Init.avail, []⟩) :: σx) live body
        exitVar σb live [] okVar
    | _ => throw Err.type
  | .whileLoop test body => do
    let info ← analyze σ test
    requireAvail σ info.root
    require (info.ty == Ty.int) Err.type
    requireFree σ live [] Mode.shared info
    let σb ← checkStmt sigs σ (body.vars ++ live) body
    require (decide (σb = σ)) Err.joinMismatch
    pure σ
  | .deferIn cleanup body => do
    let σ1 ← checkStmt sigs σ live body
    require (decide (σ1 = σ)) Err.joinMismatch
    let σ2 ← checkStmt sigs σ1 live cleanup
    require (decide (σ2 = σ1)) Err.joinMismatch
    pure σ2
  | .errDeferIn cleanup body => do
    let σ1 ← checkStmt sigs σ live body
    require (decide (σ1 = σ)) Err.joinMismatch
    let σ2 ← checkStmt sigs σ1 live cleanup
    require (decide (σ2 = σ1)) Err.joinMismatch
    pure σ2
  | .repeatN 0 _ => pure σ
  | .repeatN (n + 1) body => do
    let σ1 ← checkStmt sigs σ (body.vars ++ live) body
    checkStmt sigs σ1 live (.repeatN n body)
  | .consume target => do
    let x ← wholeVar target
    let info ← analyze σ target
    requireAvail σ x
    require info.ty.hasLinear Err.type
    requireFree σ live [] Mode.exclusive info
    pure (σ.update x fun i => { i with init := Init.moved, loans := [] })
  | .ret _ => throw Err.misplacedReturn
termination_by s => s.weight
decreasing_by
  all_goals simp_wf
  all_goals simp [Stmt.weight, Nat.add_mul, Nat.mul_add]
  all_goals omega

end MosaicCore
