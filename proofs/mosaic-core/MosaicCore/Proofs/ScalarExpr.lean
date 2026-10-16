import MosaicCore.Proofs.ScalarInv

namespace MosaicCore

def SVal (c : Config) (ty : Ty) (loans : List Loan) (v : Val) : Prop :=
  (ty = Ty.int ∧ ∃ k, v = Val.int k) ∨
    (ty = Ty.sharedRef Ty.int ∧ ∃ r, v = Val.sharedRef r ∧ Cover c [(Mode.shared, r)] loans)

structure ScalarEval (sigs : List Sig) (σ : AState) (c : Config) (later : List Var) (e : Expr)
    (t : Typed) : Prop where
  state : t.state = σ
  value : ∃ v, evalExpr sigs c later [] e = some ⟨v, c.mem, c.next, []⟩ ∧
    SVal c t.ty t.loans v

theorem except_map_ok {ε α β : Type} (f : α → β) (x : Except ε α) (b : β) :
    (f <$> x) = .ok b ↔ ∃ a, x = .ok a ∧ f a = b := by
  cases x <;> simp [Functor.map, Except.map]

theorem analyze_var_ok {σ : AState} {y : Var} {i : VarInfo} (h : σ.lookup y = some i) :
    analyze σ (.var y) = .ok ⟨i.ty, [⟨Root.frame y, []⟩], true, true, y⟩ := by
  simp [analyze, h]
  rfl

theorem copy_var_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) (y : Var)
    (t : Typed) (h : checkExpr sigs σ live held (.copy (.var y)) = .ok t) :
    ∃ i, σ.lookup y = some i ∧ i.init = .avail ∧ i.ty.isCopy = true ∧ t.ty = i.ty ∧
      t.state = σ ∧ t.loans = loansFor i.ty (σ.loansOf y) := by
  unfold checkExpr at h
  obtain ⟨info, ha, _, ⟨i, hl, hav⟩, _, hcopy, _, _, rfl⟩ := by
    simpa only [Except.bind_eq_ok', requireAvail_ok, require_ok, requireFree_ok, pure_ok] using h
  have hl' : σ.lookup y = some i := by
    cases hq : σ.lookup y with
    | none => simp [analyze, hq] at ha
    | some j =>
      simp only [analyze, hq, pure_ok] at ha
      subst ha
      simpa [hq] using hl
  rw [analyze_var_ok hl'] at ha
  have := Except.ok.inj ha
  subst this
  exact ⟨i, hl', hav, hcopy, rfl, rfl, by simp⟩

theorem borrow_var_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (y : Var) (t : Typed) (h : checkExpr sigs σ live held (.borrow .shared (.var y)) = .ok t) :
    ∃ i, σ.lookup y = some i ∧ i.init = .avail ∧ i.ty.hasBorrow = false ∧ t.ty = Ty.sharedRef i.ty ∧
      t.state = σ ∧ t.loans = [{ loc := ⟨Root.frame y, []⟩, mode := Mode.shared }] := by
  unfold checkExpr at h
  obtain ⟨info, ha, _, ⟨i, hl, hav⟩, _, hty, _, _, _, _, rfl⟩ := by
    simpa only [Except.bind_eq_ok', requireAvail_ok, require_ok, requireFree_ok, pure_ok,
      except_map_ok] using h
  have hl' : σ.lookup y = some i := by
    cases hq : σ.lookup y with
    | none => simp [analyze, hq] at ha
    | some j =>
      simp only [analyze, hq, pure_ok] at ha
      subst ha
      simpa [hq] using hl
  rw [analyze_var_ok hl'] at ha
  have := Except.ok.inj ha
  subst this
  have hwf : (i.ty.wellFormed && !i.ty.hasBorrow) = true := hty
  have hnb : i.ty.hasBorrow = false := (by simpa using hwf : _ ∧ _).2
  exact ⟨i, hl', hav, hnb, rfl, rfl, by simp⟩

theorem scalar_eval (sigs : List Sig) {σ : AState} {L live : List Var} {held : List Loan}
    {c : Config} (hI : SInv σ L c) (hres : c.result = none) (later : List Var) :
    ∀ (e : Expr) (t : Typed), e.scalar = true → (∀ y ∈ e.vars, y ∈ L) →
      checkExpr sigs σ live held e = .ok t → ScalarEval sigs σ c later e t
  | .int k, t, _, _, h => by
    simp only [checkExpr, pure_ok] at h
    subst h
    exact ⟨rfl, ⟨Val.int k, by simp [evalExpr], Or.inl ⟨rfl, k, rfl⟩⟩⟩
  | .copy (.var y), t, _, hv, h => by
    obtain ⟨i, hl, hav, _, hty, hst, hloans⟩ := copy_var_inv sigs σ live held y t h
    have hy : y ∈ L := hv y (by simp [Expr.vars, Place.root])
    obtain ⟨a, hea⟩ := hI.addr hl
    have hacc := hI.access_shared hres hea later (H := []) (by simp)
    obtain ⟨_, hk⟩ := hI.vals y i a hl hea
    refine ⟨hst, ?_⟩
    rcases hk with ⟨hi, k, hk⟩ | ⟨hi, r, hk⟩
    · refine ⟨Val.int k, ?_, Or.inl ⟨by rw [hty, hi], k, rfl⟩⟩
      simp [evalExpr, hacc, Mem.read, hk, Val.getAt, ensure, Val.whole]
    · refine ⟨Val.sharedRef r, ?_, Or.inr ⟨by rw [hty, hi], r, rfl, ?_⟩⟩
      · simp [evalExpr, hacc, Mem.read, hk, Val.getAt, ensure, Val.whole]
      · have := hI.cover y hy a (Val.sharedRef r) hea hk
        rw [hloans, hi]
        simpa [loansFor, Ty.hasBorrow, Val.refs] using this
  | .borrow .shared (.var y), t, _, hv, h => by
    obtain ⟨i, hl, hav, hnb, hty, hst, hloans⟩ := borrow_var_inv sigs σ live held y t h
    obtain ⟨a, hea⟩ := hI.addr hl
    have hacc := hI.access_shared hres hea later (H := []) (by simp)
    obtain ⟨_, hk⟩ := hI.vals y i a hl hea
    refine ⟨hst, ?_⟩
    rcases hk with ⟨hi, k, hk⟩ | ⟨hi, r, hk⟩
    · refine ⟨Val.sharedRef ⟨a, []⟩, ?_, Or.inr ⟨by rw [hty, hi], ⟨a, []⟩, rfl, ?_⟩⟩
      · simp [evalExpr, hacc, Mem.read, hk, Val.getAt, ensure, Val.whole]
      · intro hh hhm
        simp only [List.mem_singleton] at hhm
        subst hhm
        exact ⟨{ loc := ⟨Root.frame y, []⟩, mode := Mode.shared }, by rw [hloans]; simp, rfl, y, rfl, hea⟩
    · rw [hi] at hnb
      simp [Ty.hasBorrow] at hnb
  | .unit, _, hs, _, _ => by simp [Expr.scalar] at hs
  | .openResource, _, hs, _, _ => by simp [Expr.scalar] at hs
  | .copy (.fst _), _, hs, _, _ => by simp [Expr.scalar] at hs
  | .copy (.snd _), _, hs, _, _ => by simp [Expr.scalar] at hs
  | .copy (.deref _), _, hs, _, _ => by simp [Expr.scalar] at hs
  | .move _, _, hs, _, _ => by simp [Expr.scalar] at hs
  | .borrow .exclusive _, _, hs, _, _ => by simp [Expr.scalar] at hs
  | .borrow .shared (.fst _), _, hs, _, _ => by simp [Expr.scalar] at hs
  | .borrow .shared (.snd _), _, hs, _, _ => by simp [Expr.scalar] at hs
  | .borrow .shared (.deref _), _, hs, _, _ => by simp [Expr.scalar] at hs
  | .alloc _, _, hs, _, _ => by simp [Expr.scalar] at hs
  | .pair _ _, _, hs, _, _ => by simp [Expr.scalar] at hs
  | .call _ _, _, hs, _, _ => by simp [Expr.scalar] at hs

end MosaicCore
