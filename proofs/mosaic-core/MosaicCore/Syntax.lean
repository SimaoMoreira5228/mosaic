namespace MosaicCore

abbrev Var := Nat

abbrev Addr := Nat

inductive Mode where
  | shared
  | exclusive
  deriving DecidableEq, Repr

inductive Ty where
  | unit
  | int
  | lin
  | box (inner : Ty)
  | pair (left right : Ty)
  | enum (left right : Ty)
  | sharedRef (inner : Ty)
  | mutRef (inner : Ty)
  deriving Repr

def Ty.decEq : (a b : Ty) → Decidable (a = b)
  | .unit, .unit => isTrue rfl
  | .int, .int => isTrue rfl
  | .lin, .lin => isTrue rfl
  | .box a, .box b =>
    match Ty.decEq a b with
    | isFalse h => isFalse (by intro he; injection he with h1; exact h h1)
    | isTrue h => isTrue (by subst h; rfl)
  | .pair a1 a2, .pair b1 b2 =>
    match Ty.decEq a1 b1 with
    | isFalse h => isFalse (by intro he; injection he with h1 _; exact h h1)
    | isTrue h1 =>
      match Ty.decEq a2 b2 with
      | isFalse h => isFalse (by intro he; injection he with _ h2; exact h h2)
      | isTrue h2 => isTrue (by subst h1; subst h2; rfl)
  | .enum a1 a2, .enum b1 b2 =>
    match Ty.decEq a1 b1 with
    | isFalse h => isFalse (by intro he; injection he with h1 _; exact h h1)
    | isTrue h1 =>
      match Ty.decEq a2 b2 with
      | isFalse h => isFalse (by intro he; injection he with _ h2; exact h h2)
      | isTrue h2 => isTrue (by subst h1; subst h2; rfl)
  | .sharedRef a, .sharedRef b =>
    match Ty.decEq a b with
    | isFalse h => isFalse (by intro he; injection he with h1; exact h h1)
    | isTrue h => isTrue (by subst h; rfl)
  | .mutRef a, .mutRef b =>
    match Ty.decEq a b with
    | isFalse h => isFalse (by intro he; injection he with h1; exact h h1)
    | isTrue h => isTrue (by subst h; rfl)
  | .unit, .int => isFalse (by intro h; cases h)
  | .unit, .lin => isFalse (by intro h; cases h)
  | .unit, .box _ => isFalse (by intro h; cases h)
  | .unit, .pair _ _ => isFalse (by intro h; cases h)
  | .unit, .enum _ _ => isFalse (by intro h; cases h)
  | .unit, .sharedRef _ => isFalse (by intro h; cases h)
  | .unit, .mutRef _ => isFalse (by intro h; cases h)
  | .int, .unit => isFalse (by intro h; cases h)
  | .int, .lin => isFalse (by intro h; cases h)
  | .int, .box _ => isFalse (by intro h; cases h)
  | .int, .pair _ _ => isFalse (by intro h; cases h)
  | .int, .enum _ _ => isFalse (by intro h; cases h)
  | .int, .sharedRef _ => isFalse (by intro h; cases h)
  | .int, .mutRef _ => isFalse (by intro h; cases h)
  | .lin, .unit => isFalse (by intro h; cases h)
  | .lin, .int => isFalse (by intro h; cases h)
  | .lin, .box _ => isFalse (by intro h; cases h)
  | .lin, .pair _ _ => isFalse (by intro h; cases h)
  | .lin, .enum _ _ => isFalse (by intro h; cases h)
  | .lin, .sharedRef _ => isFalse (by intro h; cases h)
  | .lin, .mutRef _ => isFalse (by intro h; cases h)
  | .box _, .unit => isFalse (by intro h; cases h)
  | .box _, .int => isFalse (by intro h; cases h)
  | .box _, .lin => isFalse (by intro h; cases h)
  | .box _, .pair _ _ => isFalse (by intro h; cases h)
  | .box _, .enum _ _ => isFalse (by intro h; cases h)
  | .box _, .sharedRef _ => isFalse (by intro h; cases h)
  | .box _, .mutRef _ => isFalse (by intro h; cases h)
  | .pair _ _, .unit => isFalse (by intro h; cases h)
  | .pair _ _, .int => isFalse (by intro h; cases h)
  | .pair _ _, .lin => isFalse (by intro h; cases h)
  | .pair _ _, .box _ => isFalse (by intro h; cases h)
  | .pair _ _, .enum _ _ => isFalse (by intro h; cases h)
  | .pair _ _, .sharedRef _ => isFalse (by intro h; cases h)
  | .pair _ _, .mutRef _ => isFalse (by intro h; cases h)
  | .enum _ _, .unit => isFalse (by intro h; cases h)
  | .enum _ _, .int => isFalse (by intro h; cases h)
  | .enum _ _, .lin => isFalse (by intro h; cases h)
  | .enum _ _, .box _ => isFalse (by intro h; cases h)
  | .enum _ _, .pair _ _ => isFalse (by intro h; cases h)
  | .enum _ _, .sharedRef _ => isFalse (by intro h; cases h)
  | .enum _ _, .mutRef _ => isFalse (by intro h; cases h)
  | .sharedRef _, .unit => isFalse (by intro h; cases h)
  | .sharedRef _, .int => isFalse (by intro h; cases h)
  | .sharedRef _, .lin => isFalse (by intro h; cases h)
  | .sharedRef _, .box _ => isFalse (by intro h; cases h)
  | .sharedRef _, .pair _ _ => isFalse (by intro h; cases h)
  | .sharedRef _, .enum _ _ => isFalse (by intro h; cases h)
  | .sharedRef _, .mutRef _ => isFalse (by intro h; cases h)
  | .mutRef _, .unit => isFalse (by intro h; cases h)
  | .mutRef _, .int => isFalse (by intro h; cases h)
  | .mutRef _, .lin => isFalse (by intro h; cases h)
  | .mutRef _, .box _ => isFalse (by intro h; cases h)
  | .mutRef _, .pair _ _ => isFalse (by intro h; cases h)
  | .mutRef _, .enum _ _ => isFalse (by intro h; cases h)
  | .mutRef _, .sharedRef _ => isFalse (by intro h; cases h)

instance : DecidableEq Ty := Ty.decEq

namespace Ty

def isCopy : Ty → Bool
  | unit => true
  | int => true
  | lin => false
  | box _ => false
  | pair left right => left.isCopy && right.isCopy
  | enum left right => left.isCopy && right.isCopy
  | sharedRef _ => true
  | mutRef _ => false

def hasLinear : Ty → Bool
  | lin => true
  | box inner => inner.hasLinear
  | pair left right => left.hasLinear || right.hasLinear
  | enum left right => left.hasLinear || right.hasLinear
  | _ => false

def hasBorrow : Ty → Bool
  | box inner => inner.hasBorrow
  | pair left right => left.hasBorrow || right.hasBorrow
  | enum left right => left.hasBorrow || right.hasBorrow
  | sharedRef _ => true
  | mutRef _ => true
  | _ => false

def borrowModes : Ty → List Mode
  | box inner => inner.borrowModes
  | pair left right => left.borrowModes ++ right.borrowModes
  | enum left right => left.borrowModes ++ right.borrowModes
  | sharedRef _ => [Mode.shared]
  | mutRef _ => [Mode.exclusive]
  | _ => []

def wellFormed : Ty → Bool
  | box inner => !inner.hasBorrow && inner.wellFormed
  | pair left right => left.wellFormed && right.wellFormed
  | enum left right => left.wellFormed && right.wellFormed
  | sharedRef inner => !inner.hasBorrow && inner.wellFormed
  | mutRef inner => !inner.hasBorrow && inner.wellFormed
  | _ => true

end Ty

inductive Place where
  | var (x : Var)
  | fst (inner : Place)
  | snd (inner : Place)
  | deref (inner : Place)
  deriving DecidableEq, Repr

namespace Place

def root : Place → Var
  | var x => x
  | fst inner => inner.root
  | snd inner => inner.root
  | deref inner => inner.root

end Place

inductive Expr where
  | unit
  | int (n : Int)
  | copy (p : Place)
  | move (p : Place)
  | borrow (mode : Mode) (p : Place)
  | alloc (inner : Expr)
  | openResource
  | pair (left right : Expr)
  | variant (left right : Ty) (tag : Bool) (payload : Expr)
  | call (callee : Nat) (args : List Expr)
  deriving Repr

inductive Stmt where
  | skip
  | seq (first second : Stmt)
  | letIn (x : Var) (init : Expr) (body : Stmt)
  | assign (target : Place) (value : Expr)
  | cond (test : Place) (thenBranch elseBranch : Stmt)
  | matchEnum (scrutinee : Var) (leftVar : Var) (leftBody : Stmt)
      (rightVar : Var) (rightBody : Stmt)
  | tryEnum (scrutinee : Var) (okVar : Var) (body : Stmt)
  | whileLoop (test : Place) (body : Stmt)
  | deferIn (cleanup body : Stmt)
  | errDeferIn (cleanup body : Stmt)
  | repeatN (count : Nat) (body : Stmt)
  | consume (target : Place)
  | ret (value : Expr)
  deriving Repr

inductive RetKind where
  | unit
  | fresh
  | view
  deriving DecidableEq, Repr

structure Sig where
  hasSelf : Bool
  params : List Ty
  ret : RetKind
  deriving Repr

structure Func where
  params : List (Var × Ty)
  locals : List (Var × Expr)
  body : Stmt
  result : Expr
  deriving Repr

structure Program where
  sigs : List Sig
  funcs : List Func
  deriving Repr

mutual

def Expr.vars : Expr → List Var
  | .unit => []
  | .int _ => []
  | .copy p => [p.root]
  | .move p => [p.root]
  | .borrow _ p => [p.root]
  | .alloc inner => inner.vars
  | .openResource => []
  | .pair left right => left.vars ++ right.vars
  | .variant _ _ _ payload => payload.vars
  | .call _ args => Expr.listVars args

def Expr.listVars : List Expr → List Var
  | [] => []
  | e :: rest => e.vars ++ Expr.listVars rest

end

def Stmt.vars : Stmt → List Var
  | .skip => []
  | .seq first second => first.vars ++ second.vars
  | .letIn x init body => init.vars ++ body.vars.filter (· != x)
  | .assign target value => target.root :: value.vars
  | .cond test t e => test.root :: (t.vars ++ e.vars)
  | .matchEnum x y t z e =>
    x :: ((t.vars.filter (· != y)) ++ (e.vars.filter (· != z)))
  | .tryEnum x y body => x :: body.vars.filter (· != y)
  | .whileLoop test body => test.root :: body.vars
  | .deferIn cleanup body => cleanup.vars ++ body.vars
  | .errDeferIn cleanup body => cleanup.vars ++ body.vars
  | .repeatN _ body => body.vars
  | .consume target => [target.root]
  | .ret value => value.vars

def Stmt.weight : Stmt → Nat
  | .skip => 1
  | .seq first second => first.weight + second.weight + 1
  | .letIn _ _ body => body.weight + 1
  | .assign _ _ => 1
  | .cond _ t e => t.weight + e.weight + 1
  | .matchEnum _ _ t _ e => t.weight + e.weight + 2
  | .tryEnum _ _ body => body.weight + 2
  | .whileLoop _ body => body.weight + 2
  | .deferIn cleanup body => cleanup.weight + body.weight + 1
  | .errDeferIn cleanup body => cleanup.weight + body.weight + 1
  | .repeatN count body => count * (body.weight + 2) + 1
  | .consume _ => 1
  | .ret _ => 1

def Sig.source (s : Sig) : Option Nat :=
  if s.hasSelf then
    if s.params.isEmpty then none else some 0
  else
    match (List.range s.params.length).filter
        (fun i => (s.params[i]?.map Ty.hasBorrow).getD false) with
    | [i] => some i
    | _ => none

def Sig.resultTy (s : Sig) : Option Ty :=
  match s.ret with
  | .unit => some Ty.unit
  | .fresh => some (Ty.box Ty.int)
  | .view => s.source.bind fun i => s.params[i]?

end MosaicCore
