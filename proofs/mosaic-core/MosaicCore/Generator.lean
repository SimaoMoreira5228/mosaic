import MosaicCore.Harness

namespace MosaicCore

abbrev Gen := StateM Nat

def rand (bound : Nat) : Gen Nat := do
  let s ← get
  let s' := (s * 6364136223846793005 + 1442695040888963407) % 18446744073709551616
  set s'
  pure ((s' / 65536) % (max bound 1))

def pick {α : Type} [Inhabited α] (xs : List α) : Gen α := do
  let i ← rand xs.length
  pure (xs.getD i default)

abbrev TEnv := List (Var × Ty)

def tyPool : List Ty :=
  [Ty.int, Ty.int, Ty.box Ty.int, Ty.lin, Ty.pair (Ty.box Ty.int) Ty.int,
   Ty.sharedRef Ty.int, Ty.mutRef Ty.int, Ty.sharedRef (Ty.box Ty.int),
   Ty.pair (Ty.sharedRef Ty.int) Ty.int, Ty.box (Ty.box Ty.int), Ty.unit,
   Ty.mutRef (Ty.pair Ty.int Ty.int), Ty.pair Ty.int Ty.int,
   Ty.pair (Ty.box Ty.int) (Ty.sharedRef Ty.int), Ty.pair (Ty.mutRef Ty.int) (Ty.mutRef Ty.int),
   Ty.mutRef (Ty.box Ty.int), Ty.pair (Ty.mutRef (Ty.box Ty.int)) (Ty.sharedRef Ty.int),
   Ty.pair (Ty.sharedRef Ty.int) (Ty.sharedRef Ty.int),
   Ty.pair (Ty.mutRef Ty.int) Ty.int, Ty.pair (Ty.mutRef Ty.int) (Ty.sharedRef Ty.int),
   Ty.sharedRef (Ty.pair Ty.int Ty.int), Ty.mutRef (Ty.box Ty.int),
   Ty.enum Ty.int Ty.int, Ty.enum Ty.int Ty.unit, Ty.enum (Ty.box Ty.int) Ty.int,
   Ty.enum Ty.unit (Ty.box Ty.int)]

instance : Inhabited Ty := ⟨Ty.unit⟩

instance : Inhabited Place := ⟨Place.var 0⟩

def fuzzSigs : List Sig :=
  [ { hasSelf := true, params := [Ty.mutRef (Ty.box Ty.int)], ret := .fresh }
  , { hasSelf := true, params := [Ty.sharedRef (Ty.box Ty.int)], ret := .view }
  , { hasSelf := true, params := [Ty.pair (Ty.sharedRef Ty.int) Ty.int], ret := .view }
  , { hasSelf := false, params := [Ty.lin], ret := .unit }
  , { hasSelf := false, params := [Ty.box Ty.int], ret := .unit }
  , { hasSelf := false, params := [Ty.mutRef Ty.int], ret := .view }
  , { hasSelf := false, params := [Ty.sharedRef Ty.int, Ty.sharedRef Ty.int], ret := .unit }
  , { hasSelf := true, params := [Ty.mutRef (Ty.box Ty.int)], ret := .view }
  , { hasSelf := true, params := [Ty.pair (Ty.mutRef Ty.int) Ty.int], ret := .view }
  , { hasSelf := true, params := [Ty.mutRef (Ty.pair Ty.int Ty.int), Ty.sharedRef Ty.int],
      ret := .view }
  , { hasSelf := false, params := [Ty.pair (Ty.mutRef Ty.int) (Ty.sharedRef Ty.int)],
      ret := .unit } ]

def placesOf (env : TEnv) : List (Place × Ty) :=
  let step (ps : List (Place × Ty)) : List (Place × Ty) :=
    ps.flatMap fun (p, t) =>
      match t with
      | .pair l r => [(Place.fst p, l), (Place.snd p, r)]
      | .box inner => [(Place.deref p, inner)]
      | .sharedRef inner => [(Place.deref p, inner)]
      | .mutRef inner => [(Place.deref p, inner)]
      | _ => []
  let base := env.map fun (x, t) => (Place.var x, t)
  let l1 := step base
  base ++ l1 ++ step l1

def placesOfTy (env : TEnv) (ty : Ty) : List Place :=
  ((placesOf env).filter fun (_, t) => t == ty).map Prod.fst

def baseLit : Ty → Expr
  | .int => Expr.int 3
  | .lin => Expr.openResource
  | .unit => Expr.unit
  | _ => Expr.unit

mutual

def genExpr (env : TEnv) : Nat → Ty → Gen Expr
  | 0, ty => pure (baseLit ty)
  | d + 1, ty => do
    let choice ← rand 14
    let places := placesOfTy env ty
    let fallback : Gen Expr := do
      match ty with
      | .box inner => do pure (Expr.alloc (← genExpr env d inner))
      | .pair l r => do pure (Expr.pair (← genExpr env d l) (← genExpr env d r))
      | .sharedRef inner =>
        match placesOfTy env inner with
        | [] => pure Expr.unit
        | ps => do pure (Expr.borrow Mode.shared (← pick ps))
      | .mutRef inner =>
        match placesOfTy env inner with
        | [] => pure Expr.unit
        | ps => do pure (Expr.borrow Mode.exclusive (← pick ps))
      | .enum l r => do
        let c ← rand 2
        let tag : Bool := c != 0
        let pty := if tag then r else l
        let p ← genExpr env d pty
        pure (Expr.variant l r tag p)
      | t => pure (baseLit t)
    if choice < 4 && !places.isEmpty then
      let p ← pick places
      pure (if ty.isCopy && choice < 2 then Expr.copy p else Expr.move p)
    else if choice == 4 then
      let callable := (List.range fuzzSigs.length).filter fun i =>
        (fuzzSigs[i]?.bind Sig.resultTy) == some ty
      match callable with
      | [] => fallback
      | _ =>
        let i ← pick callable
        match fuzzSigs[i]? with
        | some sig => do
          let args ← sig.params.mapM (genExpr env d)
          pure (Expr.call i args)
        | none => fallback
    else
      fallback

end

def genStmt (env : TEnv) (fresh : Var) : Nat → Gen Stmt
  | 0 => pure Stmt.skip
  | d + 1 => do
    let choice ← rand 14
    let places := placesOf env
    match choice with
    | 0 | 1 | 2 =>
      match places with
      | [] => pure Stmt.skip
      | _ => do
        let (p, t) ← pick places
        pure (Stmt.assign p (← genExpr env 2 t))
    | 3 => do
      let ints := placesOfTy env Ty.int
      match ints with
      | [] => pure Stmt.skip
      | _ => do
        let p ← pick ints
        pure (Stmt.cond p (← genStmt env fresh d) (← genStmt env fresh d))
    | 4 => do pure (Stmt.repeatN (← rand 3) (← genStmt env fresh d))
    | 5 =>
      match (env.filter fun (_, t) => t == Ty.lin) with
      | [] => pure Stmt.skip
      | ls => do
        let (x, _) ← pick ls
        pure (Stmt.consume (Place.var x))
    | 6 => do
      let t ← pick tyPool
      let e ← genExpr env 2 t
      pure (Stmt.letIn fresh e (← genStmt ((fresh, t) :: env) (fresh + 1) d))
    | 7 =>
      let enums := places.filter fun (_, t) =>
        match t with
        | .enum _ _ => true
        | _ => false
      match enums with
      | [] => pure Stmt.skip
      | _ =>
        let (p, t) ← pick enums
        match p, t with
        | .var x, .enum l r =>
          let b1 := fresh
          let b2 := fresh + 1
          let left ← genStmt ((b1, l) :: env) (fresh + 2) d
          let right ← genStmt ((b2, r) :: env) (fresh + 2) d
          pure (Stmt.matchEnum x b1 left b2 right)
        | _, _ => pure Stmt.skip
    | 8 =>
      let enums := places.filter fun (_, t) =>
        match t with
        | .enum _ _ => true
        | _ => false
      match enums with
      | [] => pure Stmt.skip
      | _ =>
        let (p, t) ← pick enums
        match p, t with
        | .var x, .enum l _ =>
          let b := fresh
          let body ← genStmt ((b, l) :: env) (fresh + 1) d
          pure (Stmt.tryEnum x b body)
        | _, _ => pure Stmt.skip
    | 9 =>
      let ints := env.filter fun (_, t) => t == Ty.int
      match ints with
      | [] => pure Stmt.skip
      | _ =>
        let (x, _) ← pick ints
        pure (Stmt.whileLoop (.var x) (.assign (.var x) (.int 0)))
    | 10 =>
      let ints := env.filter fun (_, t) => t == Ty.int
      match ints with
      | [] => pure Stmt.skip
      | _ =>
        let (x, _) ← pick ints
        let a ← genStmt env (fresh + 1) d
        pure (Stmt.deferIn (.assign (.var x) (.int 5)) a)
    | 11 =>
      let ints := env.filter fun (_, t) => t == Ty.int
      match ints with
      | [] => pure Stmt.skip
      | _ =>
        let (x, _) ← pick ints
        let a ← genStmt env (fresh + 1) d
        pure (Stmt.errDeferIn (.assign (.var x) (.int 5)) a)
    | _ => do
      let a ← genStmt env fresh d
      let b ← genStmt env fresh d
      pure (Stmt.seq a b)

def genFunc : Gen Func := do
  let paramCount ← rand 3
  let mut env : TEnv := []
  let mut params : List (Var × Ty) := []
  for i in List.range paramCount do
    let t ← pick tyPool
    params := params ++ [(i, t)]
    env := (i, t) :: env
  let localCount ← rand 5
  let mut locals : List (Var × Expr) := []
  for i in List.range localCount do
    let t ← pick tyPool
    let e ← genExpr env 3 t
    locals := locals ++ [(10 + i, e)]
    env := (10 + i, t) :: env
  let body ← genStmt env 100 5
  let rt ← pick tyPool
  let result ← genExpr env 2 rt
  pure { params, locals, body, result }

end MosaicCore
