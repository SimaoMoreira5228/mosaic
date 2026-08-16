import MosaicCore.CheckFunc
import MosaicCore.Start

namespace MosaicCore

inductive Verdict where
  | clean
  | leaked (cells : List Addr)
  | danglingResult
  | stuck
  | outOfFuel
  deriving Repr

def Val.refAddrs (v : Val) : List Addr :=
  v.refs.map fun (_, r) => r.addr

def ownedCells (m : Mem) : Nat → Val → List Addr
  | 0, _ => []
  | fuel + 1, .box a => a :: ((m a).map (ownedCells m fuel)).getD []
  | _ + 1, .res a => [a]
  | fuel + 1, .pair l r => ownedCells m fuel l ++ ownedCells m fuel r
  | _, _ => []

def Config.classify (c : Config) (external : List Addr) : Verdict :=
  let handedOver := match c.result with
    | some v => ownedCells c.mem 64 v
    | none => []
  let callerOwned := external.flatMap fun a =>
    a :: ((c.mem a).map (ownedCells c.mem 64)).getD []
  let leaked := c.liveCells.filter fun a => !callerOwned.contains a && !handedOver.contains a
  let dangling := match c.result with
    | some v => v.refAddrs.any fun a => (c.mem a).isNone
    | none => false
  if !leaked.isEmpty then Verdict.leaked leaked
  else if dangling then Verdict.danglingResult
  else Verdict.clean

def execute (sigs : List Sig) (f : Func) (fuel : Nat := 2000) : Verdict :=
  let s := f.start
  match run sigs fuel s.config with
  | .finished c => c.classify s.external
  | .stuck _ => Verdict.stuck
  | .outOfFuel _ => Verdict.outOfFuel

def verdictOk : Verdict → Bool
  | .clean => true
  | _ => false

end MosaicCore
