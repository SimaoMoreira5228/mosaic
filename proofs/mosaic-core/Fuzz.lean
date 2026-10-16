import MosaicCore.StoredGenerator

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

structure StoredTally where
  total : Nat := 0
  accepted : Nat := 0
  withStoredBorrow : Nat := 0
  unsafeAccepted : Nat := 0
  danglingLive : Nat := 0
  deriving Repr

def runStored (seed : Nat) (t : StoredTally) : StoredTally :=
  let (f, _) := genStoredFunc.run seed
  let t := { t with total := t.total + 1 }
  match checkResult ⟨[], [f]⟩ with
  | .error _ => t
  | .ok _ =>
    let t := { t with accepted := t.accepted + 1
                      withStoredBorrow :=
                        t.withStoredBorrow + if f.body.storesBorrow then 1 else 0 }
    let t := if verdictOk (execute [] f) then t
      else { t with unsafeAccepted := t.unsafeAccepted + 1 }
    if refsAliveThroughout [] 2000 f.start.config then t
    else { t with danglingLive := t.danglingLive + 1 }

def main (args : List String) : IO Unit := do
  let n := (args.head?.bind String.toNat?).getD 20000
  if args.tail.head? == some "stored" then
    let mut t : StoredTally := {}
    for i in List.range n do
      t := runStored (i * 7919 + 17) t
    IO.println (repr t)
  else
    let mut t : Tally := {}
    for i in List.range n do
      t ← runOne (i * 7919 + 17) t
    IO.println (repr t)
