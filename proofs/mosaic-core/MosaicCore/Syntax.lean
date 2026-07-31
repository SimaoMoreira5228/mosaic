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
  | sharedRef (inner : Ty)
  | mutRef (inner : Ty)
  deriving DecidableEq, Repr

namespace Ty

def isCopy : Ty → Bool
  | unit => true
  | int => true
  | lin => false
  | box _ => false
  | pair left right => left.isCopy && right.isCopy
  | sharedRef _ => true
  | mutRef _ => false

def hasLinear : Ty → Bool
  | lin => true
  | box inner => inner.hasLinear
  | pair left right => left.hasLinear || right.hasLinear
  | _ => false

def hasBorrow : Ty → Bool
  | box inner => inner.hasBorrow
  | pair left right => left.hasBorrow || right.hasBorrow
  | sharedRef _ => true
  | mutRef _ => true
  | _ => false

def borrowModes : Ty → List Mode
  | box inner => inner.borrowModes
  | pair left right => left.borrowModes ++ right.borrowModes
  | sharedRef _ => [Mode.shared]
  | mutRef _ => [Mode.exclusive]
  | _ => []

def wellFormed : Ty → Bool
  | box inner => !inner.hasBorrow && inner.wellFormed
  | pair left right => left.wellFormed && right.wellFormed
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
  | call (callee : Nat) (args : List Expr)
  deriving Repr

inductive Stmt where
  | skip
  | seq (first second : Stmt)
  | letIn (x : Var) (init : Expr) (body : Stmt)
  | assign (target : Place) (value : Expr)
  | cond (test : Place) (thenBranch elseBranch : Stmt)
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
  | .repeatN _ body => body.vars
  | .consume target => [target.root]
  | .ret value => value.vars

def Stmt.weight : Stmt → Nat
  | .skip => 1
  | .seq first second => first.weight + second.weight + 1
  | .letIn _ _ body => body.weight + 1
  | .assign _ _ => 1
  | .cond _ t e => t.weight + e.weight + 1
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
