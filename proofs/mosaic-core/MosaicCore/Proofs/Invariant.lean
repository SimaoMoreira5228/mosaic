import MosaicCore.Proofs.OwnsUpdate
import MosaicCore.Static
import MosaicCore.Machine

namespace MosaicCore

def VarOK (m : Mem) (info : VarInfo) (a : Addr) (n : Cnt) : Prop :=
  ∃ v, m a = some v ∧
    match info.init with
    | .avail => Owns m info.ty v n
    | .maybe => (v = .gone ∧ n = 0) ∨ Owns m info.ty v n
    | _ => v = .gone ∧ n = 0

inductive EnvOK (m : Mem) : AState → List (Var × Addr) → Cnt → Prop
  | nil : EnvOK m [] [] 0
  | cons (x : Var) (info : VarInfo) (a : Addr) (n rest total : Cnt) (σ : AState)
      (env : List (Var × Addr)) :
      VarOK m info a n → EnvOK m σ env rest → total = Cnt.one a + n + rest →
      EnvOK m ((x, info) :: σ) ((x, a) :: env) total

def NodupKeys (σ : AState) : Prop := (σ.map Prod.fst).Nodup

structure Acct (c : Config) (tot : Cnt) : Prop where
  le : ∀ a, tot a ≤ 1
  iff : ∀ a, (c.mem a).isSome = true ↔ tot a = 1
  fresh : ∀ a, c.next ≤ a → c.mem a = none

def Inv (σ : AState) (c : Config) (fl : Cnt) : Prop :=
  ∃ env, EnvOK c.mem σ c.env env ∧ NodupKeys σ ∧ Acct c (env + fl)

theorem VarOK.frame {m m' : Mem} {info : VarInfo} {a : Addr} {n : Cnt} (h : VarOK m info a n)
    (hm : ∀ b, 0 < (Cnt.one a + n) b → m' b = m b) : VarOK m' info a n := by
  obtain ⟨v, hv, hk⟩ := h
  refine ⟨v, by rw [hm a (by simp; omega), hv], ?_⟩
  have hn : ∀ b, 0 < n b → m' b = m b := fun b hb => hm b (by simp; omega)
  cases hi : info.init <;> simp only [hi] at hk ⊢
  · exact hk
  · exact Owns.frame hk hn
  · exact hk
  · rcases hk with hk | hk
    · exact Or.inl hk
    · exact Or.inr (Owns.frame hk hn)

theorem VarOK.avail {m : Mem} {info : VarInfo} {a : Addr} {n : Cnt} (h : VarOK m info a n)
    (hi : info.init = .avail) : ∃ v, m a = some v ∧ Owns m info.ty v n := by
  obtain ⟨v, hv, hk⟩ := h
  simp only [hi] at hk
  exact ⟨v, hv, hk⟩

theorem VarOK.moved {m : Mem} {info : VarInfo} {a : Addr} {n : Cnt} (h : VarOK m info a n)
    (hi : info.init = .moved) : m a = some .gone ∧ n = 0 := by
  obtain ⟨v, hv, hk⟩ := h
  simp only [hi] at hk
  obtain ⟨rfl, rfl⟩ := hk
  exact ⟨hv, rfl⟩

theorem EnvOK.frame {m m' : Mem} {σ : AState} {env : List (Var × Addr)} {e : Cnt}
    (h : EnvOK m σ env e) (hm : ∀ b, 0 < e b → m' b = m b) : EnvOK m' σ env e := by
  induction h with
  | nil => exact EnvOK.nil
  | cons x info a n rest total σ env hv hr htot ih =>
    subst htot
    refine EnvOK.cons x info a n rest _ σ env (hv.frame fun b hb => hm b ?_)
      (ih fun b hb => hm b ?_) rfl
    · simp at hb ⊢; omega
    · simp; omega

theorem EnvOK.keys {m : Mem} {σ : AState} {env : List (Var × Addr)} {e : Cnt}
    (h : EnvOK m σ env e) : σ.map Prod.fst = env.map Prod.fst := by
  induction h with
  | nil => rfl
  | cons x info a n rest total σ env _ _ _ ih => simp [ih]

theorem EnvOK.refs {m : Mem} {σ : AState} {env : List (Var × Addr)} {e : Cnt}
    (h : EnvOK m σ env e) :
    ∀ y a v, env.lookup y = some a → m a = some v → v.refs = [] := by
  induction h with
  | nil => intro y a v hl; simp [List.lookup] at hl
  | cons x info a0 n rest total σ env hv hr htot ih =>
    intro y a v hl hm
    by_cases hy : y = x
    · subst hy
      simp [List.lookup] at hl
      subst hl
      obtain ⟨w, hw, hk⟩ := hv
      rw [hw] at hm
      cases hm
      cases hi : info.init <;> simp only [hi] at hk
      · rw [hk.1]; rfl
      · exact Owns.refs hk
      · rw [hk.1]; rfl
      · rcases hk with hk | hk
        · rw [hk.1]; rfl
        · exact Owns.refs hk
    · have : (y == x) = false := beq_false_of_ne hy
      simp [List.lookup, this] at hl
      exact ih y a v hl hm

end MosaicCore
