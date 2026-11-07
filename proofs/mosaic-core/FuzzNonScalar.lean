import MosaicCore.NonScalarGenerator

open MosaicCore

structure NonScalarTally where
  total : Nat := 0
  accepted : Nat := 0
  storesBorrow : Nat := 0
  unsafeAccepted : Nat := 0
  danglingLive : Nat := 0
  deriving Repr

def runNonScalar (seed : Nat) (t : NonScalarTally) : IO NonScalarTally := do
  let (f, _) := genNonScalarFunc.run seed
  let t := { t with total := t.total + 1 }
  match checkResult ⟨[], [f]⟩ with
  | .error _ => pure t
  | .ok _ =>
    let t := { t with accepted := t.accepted + 1
                      storesBorrow := t.storesBorrow + if f.body.storesBorrow then 1 else 0 }
    let v := execute [] f
    let t ←
      if verdictOk v then pure t
      else do
        if t.unsafeAccepted < 3 then
          IO.println s!"UNSAFE seed={seed} verdict={repr v}\n{repr f}"
        pure { t with unsafeAccepted := t.unsafeAccepted + 1 }
    if refsAliveThroughout [] 2000 f.start.config then pure t
    else do
      if t.danglingLive < 3 then
        IO.println s!"DANGLING seed={seed}\n{repr f}"
      pure { t with danglingLive := t.danglingLive + 1 }

def main (args : List String) : IO Unit := do
  let n := (args.head?.bind String.toNat?).getD 20000
  let mut t : NonScalarTally := {}
  for i in List.range n do
    t ← runNonScalar (i * 7919 + 17) t
  IO.println (repr t)
