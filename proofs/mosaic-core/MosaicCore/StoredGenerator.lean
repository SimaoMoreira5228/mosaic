import MosaicCore.Generator

namespace MosaicCore

structure Scope where
  ints : List Place
  refs : List Var

def Scope.readable (s : Scope) : List Place :=
  s.ints ++ s.refs.map fun r => Place.deref (Place.var r)

def genIntExpr (s : Scope) : Gen Expr := do
  match ← rand 3 with
  | 0 => pure (Expr.int 5)
  | 1 => do pure (Expr.copy (← pick s.readable))
  | _ => do pure (Expr.copy (← pick s.ints))

def genStoredStmt (s : Scope) (fresh : Var) : Nat → Gen Stmt
  | 0 => pure Stmt.skip
  | d + 1 => do
    match ← rand 9 with
    | 0 | 1 => do pure (Stmt.assign (← pick s.ints) (← genIntExpr s))
    | 2 => do
      let target ← pick s.ints
      pure (Stmt.letIn fresh (Expr.borrow Mode.shared target)
        (← genStoredStmt { s with refs := fresh :: s.refs } (fresh + 1) d))
    | 3 =>
      match s.refs with
      | [] => pure Stmt.skip
      | _ => do
        let r ← pick s.refs
        pure (Stmt.letIn fresh (Expr.copy (Place.var r))
          (← genStoredStmt { s with refs := fresh :: s.refs } (fresh + 1) d))
    | 4 =>
      match s.refs with
      | [] => pure Stmt.skip
      | _ => do
        let r ← pick s.refs
        pure (Stmt.assign (Place.var r) (Expr.borrow Mode.shared (← pick s.ints)))
    | 5 => do
      pure (Stmt.cond (← pick s.readable) (← genStoredStmt s fresh d) (← genStoredStmt s fresh d))
    | 6 => do pure (Stmt.repeatN (← rand 3) (← genStoredStmt s fresh d))
    | _ => do
      let a ← genStoredStmt s fresh d
      let b ← genStoredStmt s fresh d
      pure (Stmt.seq a b)

def genStoredFunc : Gen Func := do
  let pairLocal : Var × Expr := (11, Expr.pair (Expr.int 1) (Expr.int 2))
  let ints : List Place :=
    [Place.var 0, Place.var 10, Place.fst (Place.var 11), Place.snd (Place.var 11)]
  let scope : Scope := ⟨ints, []⟩
  let early ← genStoredStmt scope 100 5
  let late ← genStoredStmt scope 200 4
  let result ← genIntExpr scope
  pure
    { params := [(0, Ty.int)]
      locals := [(10, Expr.int 0), pairLocal]
      body := Stmt.seq early late
      result := result }

def Config.liveRefsAlive (c : Config) : Bool :=
  (c.ks.flatMap Task.vars).all fun y =>
    match c.env.lookup y with
    | some a =>
      match c.mem a with
      | some v => v.refs.all fun (_, r) => (c.mem.read r).isSome
      | none => true
    | none => true

def refsAliveThroughout (sigs : List Sig) : Nat → Config → Bool
  | 0, _ => true
  | fuel + 1, c =>
    match c.ks with
    | [] => true
    | _ =>
      c.liveRefsAlive &&
        match step sigs c with
        | some c' => refsAliveThroughout sigs fuel c'
        | none => true

def Stmt.storesBorrow : Stmt → Bool
  | .seq a b => a.storesBorrow || b.storesBorrow
  | .letIn _ (.borrow _ _) _ => true
  | .letIn _ _ body => body.storesBorrow
  | .assign _ (.borrow _ _) => true
  | .cond _ a b => a.storesBorrow || b.storesBorrow
  | .matchEnum _ _ a _ b => a.storesBorrow || b.storesBorrow
  | .repeatN _ body => body.storesBorrow
  | _ => false

end MosaicCore
