import MosaicCore.Step

namespace MosaicCore

structure Builder where
  mem : Mem
  next : Nat
  external : List Addr

def Builder.fresh (b : Builder) (v : Val) (isExternal : Bool) : Addr × Builder :=
  (b.next,
    { mem := b.mem.set b.next (some v)
      next := b.next + 1
      external := if isExternal then b.next :: b.external else b.external })

def buildVal (inBorrow : Bool) : Ty → Builder → Val × Builder
  | .unit, b => (Val.unit, b)
  | .int, b => (Val.int 0, b)
  | .lin, b =>
    let (a, b') := b.fresh Val.unit inBorrow
    (Val.res a, b')
  | .box inner, b =>
    let (v, b1) := buildVal inBorrow inner b
    let (a, b2) := b1.fresh v inBorrow
    (Val.box a, b2)
  | .pair l r, b =>
    let (lv, b1) := buildVal inBorrow l b
    let (rv, b2) := buildVal inBorrow r b1
    (Val.pair lv rv, b2)
  | .enum l _, b =>
    let (lv, b1) := buildVal inBorrow l b
    (Val.variant false lv, b1)
  | .sharedRef inner, b =>
    let (v, b1) := buildVal true inner b
    let (a, b2) := b1.fresh v true
    (Val.sharedRef ⟨a, []⟩, b2)
  | .mutRef inner, b =>
    let (v, b1) := buildVal true inner b
    let (a, b2) := b1.fresh v true
    (Val.mutRef ⟨a, []⟩, b2)

def Func.toStmt (f : Func) : Stmt :=
  f.locals.foldr (fun (x, e) acc => Stmt.letIn x e acc) (Stmt.seq f.body (Stmt.ret f.result))

structure Start where
  config : Config
  external : List Addr

def bindStartParams : List (Var × Ty) → Builder → List (Var × Addr) → Builder × List (Var × Addr)
  | [], b, env => (b, env)
  | (x, ty) :: rest, b, env =>
    let (v, b1) := buildVal false ty b
    let (a, b2) := b1.fresh v false
    bindStartParams rest b2 ((x, a) :: env)

def Func.start (f : Func) : Start :=
  let (b, env) := bindStartParams f.params ⟨fun _ => none, 0, []⟩ []
  { config :=
      { mem := b.mem
        next := b.next
        env := env
        ks := .run f.toStmt :: env.map fun (_, a) => Task.exitScope a
        result := none
        defers := [] }
    external := b.external }

def Config.liveCells (c : Config) : List Addr :=
  (List.range c.next).filter fun a => (c.mem a).isSome

end MosaicCore
