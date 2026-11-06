import MosaicCore.Step

namespace MosaicCore

def Config.withKs (c : Config) (ks : List Task) : Config := { c with ks := ks }

def Config.withMem (c : Config) (m : Mem) : Config := { c with mem := m }

def Config.withEnv (c : Config) (env : List (Var × Addr)) : Config := { c with env := env }

@[simp] theorem Config.withKs_ks (c : Config) (ks : List Task) : (c.withKs ks).ks = ks := rfl

@[simp] theorem Config.withKs_mem (c : Config) (ks : List Task) : (c.withKs ks).mem = c.mem := rfl

@[simp] theorem Config.withKs_next (c : Config) (ks : List Task) : (c.withKs ks).next = c.next :=
  rfl

@[simp] theorem Config.withKs_env (c : Config) (ks : List Task) : (c.withKs ks).env = c.env := rfl

@[simp] theorem Config.withKs_result (c : Config) (ks : List Task) :
    (c.withKs ks).result = c.result := rfl

@[simp] theorem Config.withMem_ks (c : Config) (m : Mem) : (c.withMem m).ks = c.ks := rfl

@[simp] theorem Config.withMem_mem (c : Config) (m : Mem) : (c.withMem m).mem = m := rfl

@[simp] theorem Config.withMem_next (c : Config) (m : Mem) : (c.withMem m).next = c.next := rfl

@[simp] theorem Config.withMem_env (c : Config) (m : Mem) : (c.withMem m).env = c.env := rfl

@[simp] theorem Config.withMem_result (c : Config) (m : Mem) :
    (c.withMem m).result = c.result := rfl

@[simp] theorem Config.withEnv_ks (c : Config) (e : List (Var × Addr)) : (c.withEnv e).ks = c.ks :=
  rfl

@[simp] theorem Config.withEnv_mem (c : Config) (e : List (Var × Addr)) :
    (c.withEnv e).mem = c.mem := rfl

@[simp] theorem Config.withEnv_next (c : Config) (e : List (Var × Addr)) :
    (c.withEnv e).next = c.next := rfl

@[simp] theorem Config.withEnv_env (c : Config) (e : List (Var × Addr)) : (c.withEnv e).env = e :=
  rfl

@[simp] theorem Config.withEnv_result (c : Config) (e : List (Var × Addr)) :
    (c.withEnv e).result = c.result := rfl

@[simp] theorem Config.withKs_withKs (c : Config) (a b : List Task) :
    (c.withKs a).withKs b = c.withKs b := rfl

@[simp] theorem Config.withMem_withMem (c : Config) (a b : Mem) :
    (c.withMem a).withMem b = c.withMem b := rfl

@[simp] theorem Config.withMem_self (c : Config) : c.withMem c.mem = c := rfl

theorem Config.withMem_withKs (c : Config) (m : Mem) (ks : List Task) :
    (c.withMem m).withKs ks = (c.withKs ks).withMem m := rfl

inductive Reaches (sigs : List Sig) : Config → Config → Prop
  | refl (c : Config) : Reaches sigs c c
  | step {c c1 c2 : Config} : _root_.MosaicCore.step sigs c = some c1 →
      Reaches sigs c1 c2 → Reaches sigs c c2

namespace Reaches

theorem single {sigs : List Sig} {c c' : Config} (h : _root_.MosaicCore.step sigs c = some c') :
    Reaches sigs c c' :=
  Reaches.step h (Reaches.refl c')

theorem trans {sigs : List Sig} {a b c : Config} (h1 : Reaches sigs a b) (h2 : Reaches sigs b c) :
    Reaches sigs a c := by
  induction h1 with
  | refl => exact h2
  | step hs _ ih => exact Reaches.step hs (ih h2)

theorem run_not_stuck {sigs : List Sig} {c c' : Config} (h : Reaches sigs c c')
    (hk : c'.ks = []) :
    ∀ fuel, match run sigs fuel c with
      | .stuck _ => False
      | .finished d => d = c'
      | .outOfFuel _ => True := by
  induction h with
  | refl c =>
    intro fuel
    cases fuel with
    | zero => simp [run]
    | succ f => simp [run, hk]
  | @step c0 c1 c2 hs _ ih =>
    intro fuel
    cases fuel with
    | zero => simp [run]
    | succ f =>
      cases hks : c0.ks with
      | nil => simp [_root_.MosaicCore.step, hks] at hs
      | cons t ts =>
        simp only [run, hks, hs]
        exact ih hk f

end Reaches

theorem step_dropVal_pair {sigs : List Sig} (c : Config) (rest : List Task) (l r : Val) :
    step sigs (c.withKs (Task.dropVal (.pair l r) :: rest)) =
      some (c.withKs (Task.dropVal l :: Task.dropVal r :: rest)) := by
  simp [step, Config.withKs]

theorem step_dropVal_box {sigs : List Sig} (c : Config) (rest : List Task) (a : Addr) (w : Val)
    (h : c.mem a = some w) :
    step sigs (c.withKs (Task.dropVal (.box a) :: rest)) =
      some (c.withKs (Task.dropVal w :: Task.freeCell a :: rest)) := by
  simp [step, Config.withKs, h]

theorem step_dropVal_res {sigs : List Sig} (c : Config) (rest : List Task) (a : Addr) :
    step sigs (c.withKs (Task.dropVal (.res a) :: rest)) =
      some (c.withKs (Task.freeCell a :: rest)) := by
  simp [step, Config.withKs]

theorem step_dropVal_variant {sigs : List Sig} (c : Config) (rest : List Task) (tag : Bool)
    (payload : Val) :
    step sigs (c.withKs (Task.dropVal (.variant tag payload) :: rest)) =
      some (c.withKs (Task.dropVal payload :: rest)) := by
  simp [step, Config.withKs]

theorem step_dropVal_plain {sigs : List Sig} (c : Config) (rest : List Task) (v : Val)
    (h : ∀ l r, v ≠ .pair l r) (hb : ∀ a, v ≠ .box a)
    (hv : ∀ t p, v ≠ .variant t p) (hr : ∀ a, v ≠ .res a) :
    step sigs (c.withKs (Task.dropVal v :: rest)) = some (c.withKs rest) := by
  cases v <;> simp [step, Config.withKs] at h hb hv hr ⊢

theorem step_consumeVal_pair {sigs : List Sig} (c : Config) (rest : List Task) (l r : Val) :
    step sigs (c.withKs (Task.consumeVal (.pair l r) :: rest)) =
      some (c.withKs (Task.consumeVal l :: Task.consumeVal r :: rest)) := by
  simp [step, Config.withKs]

theorem step_consumeVal_box {sigs : List Sig} (c : Config) (rest : List Task) (a : Addr) (w : Val)
    (h : c.mem a = some w) :
    step sigs (c.withKs (Task.consumeVal (.box a) :: rest)) =
      some (c.withKs (Task.consumeVal w :: Task.freeCell a :: rest)) := by
  simp [step, Config.withKs, h]

theorem step_consumeVal_res {sigs : List Sig} (c : Config) (rest : List Task) (a : Addr) :
    step sigs (c.withKs (Task.consumeVal (.res a) :: rest)) =
      some (c.withKs (Task.freeCell a :: rest)) := by
  simp [step, Config.withKs]

theorem step_consumeVal_variant {sigs : List Sig} (c : Config) (rest : List Task) (tag : Bool)
    (payload : Val) :
    step sigs (c.withKs (Task.consumeVal (.variant tag payload) :: rest)) =
      some (c.withKs (Task.consumeVal payload :: rest)) := by
  simp [step, Config.withKs]

theorem step_consumeVal_plain {sigs : List Sig} (c : Config) (rest : List Task) (v : Val)
    (h : ∀ l r, v ≠ .pair l r) (hb : ∀ a, v ≠ .box a) (hr : ∀ a, v ≠ .res a)
    (hv : ∀ t p, v ≠ .variant t p) :
    step sigs (c.withKs (Task.consumeVal v :: rest)) = some (c.withKs rest) := by
  cases v <;> simp [step, Config.withKs] at h hb hr hv ⊢

theorem step_freeCell {sigs : List Sig} (c : Config) (rest : List Task) (a : Addr) :
    step sigs (c.withKs (Task.freeCell a :: rest)) = releaseCell (c.withKs rest) a := by
  simp [step, Config.withKs]

theorem step_exitScope {sigs : List Sig} (c : Config) (rest : List Task) (a : Addr) (v : Val)
    (h : c.mem a = some v) :
    step sigs (c.withKs (Task.exitScope a :: rest)) =
      some (c.withKs (Task.dropVal v :: Task.freeCell a :: Task.popEnv :: rest)) := by
  simp [step, Config.withKs, h]

theorem step_popEnv {sigs : List Sig} (c : Config) (rest : List Task) :
    step sigs (c.withKs (Task.popEnv :: rest)) = some ((c.withEnv c.env.tail).withKs rest) := by
  simp [step, Config.withKs, Config.withEnv]

theorem step_storeVal {sigs : List Sig} (c : Config) (rest : List Task) (r : Ref) (v : Val)
    (m : Mem) (h : c.mem.write r v = some m) :
    step sigs (c.withKs (Task.storeVal r v :: rest)) = some ((c.withMem m).withKs rest) := by
  simp [step, Config.withKs, Config.withMem, h]

end MosaicCore
