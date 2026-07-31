import MosaicCore.Generator

open MosaicCore

structure Tally where
  total : Nat := 0
  accepted : Nat := 0
  unsafeAccepted : Nat := 0
  rejectedButClean : Nat := 0
  deriving Repr

def runOne (seed : Nat) (t : Tally) : IO Tally := do
  let (f, _) := genFunc.run seed
  let t := { t with total := t.total + 1 }
  match checkResult ⟨fuzzSigs, [f]⟩ with
  | .error _ =>
    if verdictOk (execute fuzzSigs f) then
      pure { t with rejectedButClean := t.rejectedButClean + 1 }
    else
      pure t
  | .ok _ =>
    let t := { t with accepted := t.accepted + 1 }
    let v := execute fuzzSigs f
    if verdictOk v then
      pure t
    else do
      if t.unsafeAccepted < 5 then
        IO.println s!"UNSAFE seed={seed} verdict={repr v}\n{repr f}"
      pure { t with unsafeAccepted := t.unsafeAccepted + 1 }

def main (args : List String) : IO Unit := do
  let n := (args.head?.bind String.toNat?).getD 20000
  let mut t : Tally := {}
  for i in List.range n do
    t ← runOne (i * 7919 + 17) t
  IO.println (repr t)
