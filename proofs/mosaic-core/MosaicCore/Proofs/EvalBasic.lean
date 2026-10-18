import MosaicCore.Proofs.AcctLemmas
import MosaicCore.Proofs.CheckInv
import MosaicCore.Proofs.PlaceSlot

namespace MosaicCore

mutual

def Expr.noBorrow : Expr → Bool
  | .borrow _ _ => false
  | .alloc inner => inner.noBorrow
  | .pair left right => left.noBorrow && right.noBorrow
  | .variant _ _ _ payload => payload.noBorrow
  | .call _ args => Expr.listNoBorrow args
  | _ => true

def Expr.listNoBorrow : List Expr → Bool
  | [] => true
  | e :: rest => e.noBorrow && Expr.listNoBorrow rest

end

def Config.withMN (c : Config) (m : Mem) (n : Nat) : Config := { c with mem := m, next := n }

@[simp] theorem Config.withMN_mem (c : Config) (m : Mem) (n : Nat) : (c.withMN m n).mem = m := rfl

@[simp] theorem Config.withMN_next (c : Config) (m : Mem) (n : Nat) : (c.withMN m n).next = n := rfl

@[simp] theorem Config.withMN_env (c : Config) (m : Mem) (n : Nat) : (c.withMN m n).env = c.env :=
  rfl

@[simp] theorem Config.withMN_result (c : Config) (m : Mem) (n : Nat) :
    (c.withMN m n).result = c.result := rfl

@[simp] theorem Config.withMN_self (c : Config) : c.withMN c.mem c.next = c := rfl

def EvalSpec (sigs : List Sig) (σ : AState) (e : Expr) (tr : Typed) : Prop :=
  ∀ (c : Config) (later : List Var) (envC fl : Cnt),
    EnvOK c.mem σ c.env envC → NodupKeys σ → Acct c (envC + fl) → NoRefs c →
    ∃ (p : Produced) (envC' nv nc : Cnt),
      evalExpr sigs c later [] e = some p ∧ EnvOK p.mem tr.state c.env envC' ∧
        Owns p.mem tr.ty p.value nv ∧ OwnsList p.mem p.consumed nc ∧
        Acct (c.withMN p.mem p.next) (envC' + fl + nv + nc) ∧
        ∀ b, 0 < fl b → p.mem b = c.mem b

theorem nodup_of_env {m m' : Mem} {σ σ' : AState} {env : List (Var × Addr)} {e e' : Cnt}
    (h : EnvOK m σ env e) (h' : EnvOK m' σ' env e') (hn : NodupKeys σ) : NodupKeys σ' := by
  unfold NodupKeys at hn ⊢
  rw [h'.keys, ← h.keys]
  exact hn

theorem eval_unit (sigs : List Sig) (σ : AState) (tr : Typed) (hty : tr.ty = .unit)
    (hst : tr.state = σ) : EvalSpec sigs σ .unit tr := by
  intro c later envC fl hE hN hA hR
  refine ⟨⟨.unit, c.mem, c.next, []⟩, envC, 0, 0, by simp [evalExpr], ?_, ?_, ?_, ?_, ?_⟩
  · rw [hst]; exact hE
  · rw [hty]; exact Owns.unit
  · rfl
  · simp
    exact hA.congr (Cnt.ext fun a => by simp)
  · intro b _; rfl

theorem eval_int (sigs : List Sig) (σ : AState) (k : Int) (tr : Typed) (hty : tr.ty = .int)
    (hst : tr.state = σ) : EvalSpec sigs σ (.int k) tr := by
  intro c later envC fl hE hN hA hR
  refine ⟨⟨.int k, c.mem, c.next, []⟩, envC, 0, 0, by simp [evalExpr], ?_, ?_, ?_, ?_, ?_⟩
  · rw [hst]; exact hE
  · rw [hty]; exact Owns.int k
  · rfl
  · simp
    exact hA.congr (Cnt.ext fun a => by simp)
  · intro b _; rfl

theorem eval_open (sigs : List Sig) (σ : AState) (tr : Typed) (hty : tr.ty = .lin)
    (hst : tr.state = σ) : EvalSpec sigs σ .openResource tr := by
  intro c later envC fl hE hN hA hR
  have h0 := hA.free_next
  simp only [Cnt.add_apply] at h0
  have hm : ∀ b, 0 < envC b → (c.mem.set c.next (some .unit)) b = c.mem b := fun b hb => by
    have : b ≠ c.next := fun e => by subst e; omega
    simp [this]
  refine ⟨⟨.res c.next, c.mem.set c.next (some .unit), c.next + 1, []⟩, envC, Cnt.one c.next, 0,
    by simp [evalExpr], ?_, ?_, ?_, ?_, ?_⟩
  · rw [hst]; exact hE.frame hm
  · rw [hty]; exact Owns.lin _ (by simp)
  · rfl
  · have := hA.alloc (c' := c.withMN (c.mem.set c.next (some .unit)) (c.next + 1))
      (v := .unit) rfl rfl
    refine Acct.congr this ?_
    exact Cnt.ext fun a => by simp <;> omega
  · intro b hb
    have : b ≠ c.next := fun e => by subst e; omega
    simp [this]

end MosaicCore
