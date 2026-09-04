import MosaicCore.Proofs.EnvLemmas
import MosaicCore.Proofs.CheckInv

namespace MosaicCore

theorem joinInfo_inv {a b i : VarInfo} (h : joinInfo a b = .ok i) :
    i = { ty := a.ty, init := a.init.join b.init, loans := i.loans } := by
  unfold joinInfo at h
  simp only [Except.bind_eq_ok', require_ok, pure_ok] at h
  obtain ⟨_, _, _, _, rfl⟩ := h
  rfl

theorem joinInfo_ty {a b i : VarInfo} (h : joinInfo a b = .ok i) : a.ty = b.ty := by
  unfold joinInfo at h
  simp only [Except.bind_eq_ok', require_ok, pure_ok] at h
  obtain ⟨_, hty, _⟩ := h
  simpa using hty

theorem joinStates_inv {x y : Var} {a b : VarInfo} {as bs : AState} {σ' : AState}
    (h : joinStates ((x, a) :: as) ((y, b) :: bs) = .ok σ') :
    x = y ∧ ∃ i rs, joinInfo a b = .ok i ∧ joinStates as bs = .ok rs ∧ σ' = (x, i) :: rs := by
  unfold joinStates at h
  simp only [Except.bind_eq_ok', require_ok, pure_ok] at h
  obtain ⟨_, hxy, i, hi, rs, hr, rfl⟩ := h
  exact ⟨by simpa using hxy, i, rs, hi, hr, rfl⟩

theorem EnvOK.join {m : Mem} :
    ∀ {a b σ' : AState} {env : List (Var × Addr)} {e : Cnt},
      joinStates a b = .ok σ' → EnvOK m a env e → EnvOK m σ' env e
  | [], [], σ', env, e, hj, h => by
    simp [joinStates, pure, Except.pure] at hj
    subst hj
    exact h
  | (x, ia) :: as, (y, ib) :: bs, σ', env, e, hj, h => by
    obtain ⟨hxy, i, rs, hi, hr, rfl⟩ := joinStates_inv hj
    subst hxy
    cases env with
    | nil => cases h
    | cons p env0 =>
      cases h with
      | cons _ _ _ n rest _ _ _ hv hr' htot =>
        rw [joinInfo_inv hi]
        exact EnvOK.cons _ _ _ n rest _ rs env0 (hv.join_left _) (EnvOK.join hr hr') htot
  | [], _ :: _, _, _, _, hj, _ => by
    simp [joinStates, throw, throwThe, MonadExceptOf.throw] at hj
  | _ :: _, [], _, _, _, hj, _ => by
    simp [joinStates, throw, throwThe, MonadExceptOf.throw] at hj

theorem VarOK.join_right {m : Mem} {a : Addr} {n : Cnt} {ia ib : VarInfo} (l : List Loan)
    (hty : ia.ty = ib.ty) (h : VarOK m ib a n) :
    VarOK m { ty := ia.ty, init := ia.init.join ib.init, loans := l } a n := by
  obtain ⟨v, hv, hk⟩ := h
  refine ⟨v, hv, ?_⟩
  cases hi : ia.init <;> cases hj : ib.init <;> simp only [hj] at hk <;>
    simp [Init.join, hk, hty]
  all_goals first | exact hk | exact Or.inl hk | exact Or.inr hk

theorem EnvOK.join_right {m : Mem} :
    ∀ {a b σ' : AState} {env : List (Var × Addr)} {e : Cnt},
      joinStates a b = .ok σ' → EnvOK m b env e → EnvOK m σ' env e
  | [], [], σ', env, e, hj, h => by
    simp [joinStates, pure, Except.pure] at hj
    subst hj
    exact h
  | (x, ia) :: as, (y, ib) :: bs, σ', env, e, hj, h => by
    obtain ⟨hxy, i, rs, hi, hr, rfl⟩ := joinStates_inv hj
    subst hxy
    cases env with
    | nil => cases h
    | cons p env0 =>
      cases h with
      | cons _ _ _ n rest _ _ _ hv hr' htot =>
        rw [joinInfo_inv hi]
        exact EnvOK.cons _ _ _ n rest _ rs env0 (hv.join_right _ (joinInfo_ty hi))
          (EnvOK.join_right hr hr') htot
  | [], _ :: _, _, _, _, hj, _ => by
    simp [joinStates, throw, throwThe, MonadExceptOf.throw] at hj
  | _ :: _, [], _, _, _, hj, _ => by
    simp [joinStates, throw, throwThe, MonadExceptOf.throw] at hj

end MosaicCore
