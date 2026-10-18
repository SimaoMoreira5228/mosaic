import MosaicCore.Syntax

namespace MosaicCore

inductive Step where
  | fst
  | snd
  deriving DecidableEq, Repr

structure Ref where
  addr : Addr
  path : List Step
  deriving DecidableEq, Repr

inductive Val where
  | unit
  | int (n : Int)
  | box (addr : Addr)
  | res (addr : Addr)
  | pair (left right : Val)
  | variant (tag : Bool) (payload : Val)
  | sharedRef (target : Ref)
  | mutRef (target : Ref)
  | gone
  deriving DecidableEq, Repr

abbrev Mem := Nat → Option Val

def Mem.set (m : Mem) (a : Addr) (v : Option Val) : Mem :=
  fun b => if b = a then v else m b

namespace Val

def getAt : Val → List Step → Option Val
  | v, [] => some v
  | pair l _, Step.fst :: path => l.getAt path
  | pair _ r, Step.snd :: path => r.getAt path
  | _, _ => none

def setAt : Val → List Step → Val → Option Val
  | _, [], w => some w
  | pair l r, Step.fst :: path, w => (l.setAt path w).map fun l' => pair l' r
  | pair l r, Step.snd :: path, w => (r.setAt path w).map fun r' => pair l r'
  | _, _, _ => none

def whole : Val → Bool
  | gone => false
  | pair l r => l.whole && r.whole
  | variant _ payload => payload.whole
  | _ => true

def refs : Val → List (Mode × Ref)
  | sharedRef r => [(Mode.shared, r)]
  | mutRef r => [(Mode.exclusive, r)]
  | pair l r => l.refs ++ r.refs
  | variant _ payload => payload.refs
  | _ => []

end Val

def ensure (b : Bool) : Option Unit :=
  if b then some () else none

def Mem.read (m : Mem) (r : Ref) : Option Val := do
  let v ← m r.addr
  v.getAt r.path

def Mem.write (m : Mem) (r : Ref) (w : Val) : Option Mem := do
  let v ← m r.addr
  let v' ← v.setAt r.path w
  pure (m.set r.addr (some v'))

def Ref.overlaps (a b : Ref) : Bool :=
  a.addr == b.addr && (a.path.isPrefixOf b.path || b.path.isPrefixOf a.path)

def conflicts (live : List (Mode × Ref)) (access : Mode) (target : Ref) : Bool :=
  live.any fun (held, r) =>
    r.overlaps target && (access == Mode.exclusive || held == Mode.exclusive)

end MosaicCore
