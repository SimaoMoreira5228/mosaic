import MosaicCore.Value

namespace MosaicCore

inductive Task where
  | run (s : Stmt)
  | dropVal (v : Val)
  | consumeVal (v : Val)
  | storeVal (target : Ref) (v : Val)
  | freeCell (a : Addr)
  | exitScope (a : Addr)
  | popEnv
  | endDefer (errorOnly : Bool)

def Task.vars : Task → List Var
  | .run s => s.vars
  | _ => []

structure Config where
  mem : Mem
  next : Nat
  env : List (Var × Addr)
  ks : List Task
  result : Option Val
  defers : List (Bool × Stmt) := []

def Config.liveRefs (c : Config) (exempt : Option Var) (later : List Var) :
    List (Mode × Ref) :=
  let live := (c.ks.flatMap Task.vars ++ later).filter fun y => some y != exempt
  let held := live.flatMap fun y =>
    match c.env.lookup y with
    | some a =>
      match c.mem a with
      | some v => v.refs
      | none => []
    | none => []
  held ++ (c.result.map Val.refs).getD []

def resolve (c : Config) (live : List (Mode × Ref)) : Place → Option (Ref × Bool)
  | .var x => (c.env.lookup x).map fun a => (⟨a, []⟩, false)
  | .fst q => (resolve c live q).map fun (r, viaRef) => (⟨r.addr, r.path ++ [Step.fst]⟩, viaRef)
  | .snd q => (resolve c live q).map fun (r, viaRef) => (⟨r.addr, r.path ++ [Step.snd]⟩, viaRef)
  | .deref q => do
    let (r, viaRef) ← resolve c live q
    ensure (!conflicts live Mode.shared r)
    let v ← c.mem.read r
    match v with
    | .box b => some (⟨b, []⟩, viaRef)
    | .sharedRef t => some (t, true)
    | .mutRef t => some (t, true)
    | _ => none

def accessRef (c : Config) (later : List Var) (held : List (Mode × Ref)) (access : Mode)
    (p : Place) : Option Ref := do
  let (r, viaRef) ← resolve c (c.liveRefs (some p.root) later ++ held) p
  let live := c.liveRefs (if viaRef then some p.root else none) later ++ held
  ensure (!conflicts live access r)
  pure r

structure Produced where
  value : Val
  mem : Mem
  next : Nat
  consumed : List Val

def callResult (sig : Sig) (vs : List Val) (m : Mem) (n : Nat) : Option Produced :=
  match sig.ret with
  | .unit => some ⟨Val.unit, m, n, vs⟩
  | .fresh => some ⟨Val.box n, m.set n (some (Val.int 0)), n + 1, vs⟩
  | .view => do
    let i ← sig.source
    let v ← vs[i]?
    some ⟨v, m, n, vs.eraseIdx i⟩

mutual

def evalExpr (sigs : List Sig) (c : Config) (later : List Var) (held : List (Mode × Ref)) :
    Expr → Option Produced
  | .unit => some ⟨Val.unit, c.mem, c.next, []⟩
  | .int n => some ⟨Val.int n, c.mem, c.next, []⟩
  | .copy p => do
    let r ← accessRef c later held Mode.shared p
    let v ← c.mem.read r
    ensure v.whole
    some ⟨v, c.mem, c.next, []⟩
  | .move p => do
    let r ← accessRef c later held Mode.exclusive p
    let v ← c.mem.read r
    ensure v.whole
    let m ← c.mem.write r Val.gone
    some ⟨v, m, c.next, []⟩
  | .borrow mode p => do
    let r ← accessRef c later held mode p
    let v ← c.mem.read r
    ensure v.whole
    let handle := match mode with
      | .shared => Val.sharedRef r
      | .exclusive => Val.mutRef r
    some ⟨handle, c.mem, c.next, []⟩
  | .alloc inner => do
    let p ← evalExpr sigs c later held inner
    some ⟨Val.box p.next, p.mem.set p.next (some p.value), p.next + 1, p.consumed⟩
  | .openResource =>
    some ⟨Val.res c.next, c.mem.set c.next (some Val.unit), c.next + 1, []⟩
  | .pair left right => do
    let a ← evalExpr sigs c (later ++ right.vars) held left
    let b ← evalExpr sigs { c with mem := a.mem, next := a.next } later (held ++ a.value.refs) right
    some ⟨Val.pair a.value b.value, b.mem, b.next, a.consumed ++ b.consumed⟩
  | .variant _ _ tag payload => do
    let p ← evalExpr sigs c later held payload
    some ⟨Val.variant tag p.value, p.mem, p.next, p.consumed⟩
  | .call callee args => do
    let sig ← sigs[callee]?
    ensure (args.length == sig.params.length)
    let (vs, m, n, ds) ← evalArgs sigs c later held args
    let p ← callResult sig vs m n
    some { p with consumed := ds ++ p.consumed }

def evalArgs (sigs : List Sig) (c : Config) (later : List Var) (held : List (Mode × Ref)) :
    List Expr → Option (List Val × Mem × Nat × List Val)
  | [] => some ([], c.mem, c.next, [])
  | e :: rest => do
    let a ← evalExpr sigs c (later ++ Expr.listVars rest) held e
    let (vs, m, n, ds) ←
      evalArgs sigs { c with mem := a.mem, next := a.next } later (held ++ a.value.refs) rest
    some (a.value :: vs, m, n, a.consumed ++ ds)

end

end MosaicCore
