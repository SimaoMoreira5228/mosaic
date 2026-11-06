import MosaicCore.Machine

namespace MosaicCore

def releaseCell (c : Config) (a : Addr) : Option Config := do
  let _ ← c.mem a
  ensure (!conflicts (c.liveRefs none []) Mode.exclusive ⟨a, []⟩)
  some { c with mem := c.mem.set a none }

def stepStmt (sigs : List Sig) (c : Config) (rest : List Task) : Stmt → Option Config
  | .skip => some { c with ks := rest }
  | .seq a b => some { c with ks := .run a :: .run b :: rest }
  | .letIn x init body => do
    let p ← evalExpr sigs { c with ks := .run body :: rest } [] [] init
    some { c with
      mem := p.mem.set p.next (some p.value)
      next := p.next + 1
      env := (x, p.next) :: c.env
      ks := p.consumed.map Task.consumeVal ++ (.run body :: .exitScope p.next :: rest) }
  | .assign target value => do
    let p ← evalExpr sigs { c with ks := rest } [target.root] [] value
    let c1 : Config := { c with mem := p.mem, next := p.next, ks := rest }
    let r ← accessRef c1 [] p.value.refs Mode.exclusive target
    let old ← p.mem.read r
    some { c1 with
      ks := p.consumed.map Task.consumeVal ++ (.dropVal old :: .storeVal r p.value :: rest) }
  | .cond test t e => do
    let c1 : Config := { c with ks := rest }
    let r ← accessRef c1 [] [] Mode.shared test
    match ← c.mem.read r with
    | .int n => some { c1 with ks := .run (if n != 0 then t else e) :: rest }
    | _ => none
  | .matchEnum x y left z right => do
    let c1 : Config := { c with ks := rest }
    let r ← accessRef c1 [] [] Mode.exclusive (.var x)
    let v ← c.mem.read r
    ensure v.whole
    let m ← c.mem.write r Val.gone
    match v with
    | .variant tag payload =>
      let (b, body) := if tag then (z, right) else (y, left)
      some { c with
        mem := m.set c.next (some payload)
        next := c.next + 1
        env := (b, c.next) :: c.env
        ks := Task.run body :: Task.exitScope c.next :: rest }
    | _ => none
  | .tryEnum x okVar body => do
    let c1 : Config := { c with ks := rest }
    let r ← accessRef c1 [] [] Mode.exclusive (.var x)
    let v ← c.mem.read r
    ensure v.whole
    let m ← c.mem.write r Val.gone
    match v with
    | .variant tag payload =>
      if tag then
        let pending := c.defers.map fun entry => Task.run entry.2
        some { c with
          mem := m
          defers := []
          result := some (Val.variant true payload)
          ks := pending ++ c.env.map fun p => Task.exitScope p.2 }
      else
        some { c with
          mem := m.set c.next (some payload)
          next := c.next + 1
          env := (okVar, c.next) :: c.env
          ks := Task.run body :: Task.exitScope c.next :: rest }
    | _ => none
  | .whileLoop test body => do
    let c1 : Config := { c with ks := rest }
    let r ← accessRef c1 [] [] Mode.shared test
    match ← c.mem.read r with
    | .int n =>
      if n != 0 then
        some { c with ks := Task.run body :: Task.run (.whileLoop test body) :: rest }
      else some { c with ks := rest }
    | _ => none
  | .deferIn cleanup body =>
    some { c with
      defers := (false, cleanup) :: c.defers
      ks := Task.run body :: Task.endDefer false :: rest }
  | .errDeferIn cleanup body =>
    some { c with
      defers := (true, cleanup) :: c.defers
      ks := Task.run body :: Task.endDefer true :: rest }
  | .repeatN 0 _ => some { c with ks := rest }
  | .repeatN (n + 1) body => some { c with ks := .run body :: .run (.repeatN n body) :: rest }
  | .consume target => do
    let c1 : Config := { c with ks := rest }
    let r ← accessRef c1 [] [] Mode.exclusive target
    let v ← c.mem.read r
    ensure v.whole
    let m ← c.mem.write r Val.gone
    some { c1 with mem := m, ks := .consumeVal v :: rest }
  | .ret value => do
    let p ← evalExpr sigs { c with ks := rest } [] [] value
    some { c with
      mem := p.mem
      next := p.next
      result := some p.value
      ks := p.consumed.map Task.consumeVal ++ rest }

def step (sigs : List Sig) (c : Config) : Option Config :=
  match c.ks with
  | [] => none
  | t :: rest =>
    let c0 : Config := { c with ks := rest }
    match t with
    | .run s => stepStmt sigs c rest s
    | .dropVal v =>
      match v with
      | .pair l r => some { c0 with ks := .dropVal l :: .dropVal r :: rest }
      | .variant _ payload => some { c0 with ks := .dropVal payload :: rest }
      | .box b => do
        let w ← c.mem b
        some { c0 with ks := .dropVal w :: .freeCell b :: rest }
      | .res a => some { c0 with ks := .freeCell a :: rest }
      | _ => some c0
    | .consumeVal v =>
      match v with
      | .pair l r => some { c0 with ks := .consumeVal l :: .consumeVal r :: rest }
      | .variant _ payload => some { c0 with ks := .consumeVal payload :: rest }
      | .box b => do
        let w ← c.mem b
        some { c0 with ks := .consumeVal w :: .freeCell b :: rest }
      | .res a => some { c0 with ks := .freeCell a :: rest }
      | _ => some c0
    | .storeVal r v => do
      let m ← c.mem.write r v
      some { c0 with mem := m }
    | .freeCell a => releaseCell c0 a
    | .exitScope a => do
      let v ← c.mem a
      some { c0 with ks := .dropVal v :: .freeCell a :: .popEnv :: rest }
    | .popEnv => some { c0 with env := c0.env.tail }
    | .endDefer errorOnly =>
      match c.defers with
      | [] => some { c0 with ks := rest }
      | (_, cleanup) :: defers0 =>
        some { c0 with
          defers := defers0
          ks := if errorOnly then rest else Task.run cleanup :: rest }

inductive Outcome where
  | finished (c : Config)
  | stuck (c : Config)
  | outOfFuel (c : Config)

def run (sigs : List Sig) : Nat → Config → Outcome
  | 0, c => .outOfFuel c
  | fuel + 1, c =>
    match c.ks with
    | [] => .finished c
    | _ =>
      match step sigs c with
      | some c' => run sigs fuel c'
      | none => .stuck c

end MosaicCore
