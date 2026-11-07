import MosaicCore.StoredGenerator

namespace MosaicCore

def nonScalarTyPool : List Ty :=
  [Ty.sharedRef Ty.int, Ty.mutRef Ty.int, Ty.sharedRef (Ty.box Ty.int),
   Ty.mutRef (Ty.box Ty.int), Ty.sharedRef (Ty.pair Ty.int Ty.int),
   Ty.mutRef (Ty.pair Ty.int Ty.int), Ty.sharedRef (Ty.pair (Ty.box Ty.int) Ty.int),
   Ty.mutRef (Ty.pair (Ty.box Ty.int) Ty.int), Ty.sharedRef (Ty.box (Ty.box Ty.int)),
   Ty.mutRef (Ty.box (Ty.box Ty.int)), Ty.pair (Ty.box Ty.int) (Ty.sharedRef Ty.int),
   Ty.pair (Ty.box Ty.int) (Ty.mutRef Ty.int), Ty.pair (Ty.sharedRef Ty.int) (Ty.sharedRef Ty.int),
   Ty.pair (Ty.mutRef Ty.int) (Ty.mutRef Ty.int), Ty.pair (Ty.mutRef (Ty.box Ty.int)) (Ty.mutRef Ty.int),
   Ty.pair (Ty.sharedRef Ty.int) Ty.int, Ty.pair (Ty.mutRef Ty.int) Ty.int]

def ownedTyPool : List Ty :=
  [Ty.int, Ty.box Ty.int, Ty.pair Ty.int Ty.int, Ty.pair (Ty.box Ty.int) Ty.int,
   Ty.box (Ty.box Ty.int), Ty.pair (Ty.pair Ty.int Ty.int) (Ty.box Ty.int),
   Ty.box (Ty.pair Ty.int Ty.int), Ty.pair (Ty.box Ty.int) (Ty.box Ty.int)]

def refTyOf (inner : Ty) (shared : Bool) : Ty :=
  if shared then Ty.sharedRef inner else Ty.mutRef inner

def genNonScalarStmt (env : TEnv) (fresh : Var) : Nat → Gen Stmt
  | 0 => pure Stmt.skip
  | d + 1 => do
    let places := placesOf env
    let refPlaces := places.filter fun (_, t) => t.hasBorrow
    let ownedPlaces := places.filter fun (_, t) => !t.hasBorrow
    match ← rand 12 with
    | 0 | 1 | 2 | 3 => do
      let t ← pick nonScalarTyPool
      let e ← genExpr env 2 t
      pure (Stmt.letIn fresh e (← genNonScalarStmt ((fresh, t) :: env) (fresh + 1) d))
    | 4 | 5 | 6 =>
      match refPlaces with
      | [] => pure Stmt.skip
      | _ => do
        let (p, t) ← pick refPlaces
        pure (Stmt.assign p (← genExpr env 2 t))
    | 7 | 8 =>
      match ownedPlaces with
      | [] => pure Stmt.skip
      | _ => do
        let (p, t) ← pick ownedPlaces
        pure (Stmt.assign p (← genExpr env 2 t))
    | 9 => do
      match placesOfTy env Ty.int with
      | [] => pure Stmt.skip
      | ints => do
        let p ← pick ints
        pure (Stmt.cond p (← genNonScalarStmt env fresh d) (← genNonScalarStmt env fresh d))
    | 10 => do pure (Stmt.repeatN (← rand 3) (← genNonScalarStmt env fresh d))
    | _ => do
      let a ← genNonScalarStmt env fresh d
      let b ← genNonScalarStmt env fresh d
      pure (Stmt.seq a b)

def genNonScalarFunc : Gen Func := do
  let mut env : TEnv := []
  let mut params : List (Var × Ty) := []
  for i in List.range (← rand 3) do
    let t ← pick (ownedTyPool ++ nonScalarTyPool)
    params := params ++ [(i, t)]
    env := (i, t) :: env
  let mut locals : List (Var × Expr) := []
  for i in List.range (2 + (← rand 4)) do
    let t ← pick (ownedTyPool ++ nonScalarTyPool)
    let e ← genExpr env 3 t
    locals := locals ++ [(10 + i, e)]
    env := (10 + i, t) :: env
  let body ← genNonScalarStmt env 100 6
  pure { params, locals, body, result := Expr.unit }

end MosaicCore
