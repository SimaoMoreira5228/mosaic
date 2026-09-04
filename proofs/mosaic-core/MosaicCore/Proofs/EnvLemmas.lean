import MosaicCore.Proofs.Invariant

namespace MosaicCore

theorem AState.update_cons (y : Var) (i : VarInfo) (σ : AState) (x : Var)
    (f : VarInfo → VarInfo) :
    AState.update ((y, i) :: σ) x f =
      (if y = x then (y, f i) else (y, i)) :: AState.update σ x f := by
  simp [AState.update]

theorem AState.update_of_not_mem (σ : AState) (x : Var) (f : VarInfo → VarInfo)
    (h : x ∉ σ.map Prod.fst) : AState.update σ x f = σ := by
  induction σ with
  | nil => rfl
  | cons e rest ih =>
    obtain ⟨y, i⟩ := e
    simp only [List.map_cons, List.mem_cons, not_or] at h
    rw [AState.update_cons, ih h.2]
    simp [Ne.symm h.1]

theorem EnvOK.split {m : Mem} {σ : AState} {env : List (Var × Addr)} {e : Cnt}
    (h : EnvOK m σ env e) (hn : NodupKeys σ) {x : Var} {info : VarInfo}
    (hl : σ.lookup x = some info) :
    ∃ a n ctx, env.lookup x = some a ∧ VarOK m info a n ∧ e = ctx + Cnt.one a + n ∧
      ∀ (m' : Mem) (info' : VarInfo) (n' : Cnt), (∀ b, 0 < ctx b → m' b = m b) →
        VarOK m' info' a n' →
        EnvOK m' (AState.update σ x fun _ => info') env (ctx + Cnt.one a + n') := by
  induction h with
  | nil => simp [List.lookup] at hl
  | cons y i a0 nh rest total σ0 env0 hv hr htot ih =>
    unfold NodupKeys at hn
    simp only [List.map_cons, List.nodup_cons] at hn
    by_cases hxy : x = y
    · subst hxy
      simp [List.lookup] at hl
      subst hl
      refine ⟨a0, nh, rest, by simp [List.lookup], hv, ?_, ?_⟩
      · subst htot
        exact Cnt.ext fun b => by simp; omega
      · intro m' info' n' hm hv'
        rw [AState.update_cons, AState.update_of_not_mem σ0 x _ hn.1]
        simp only [ite_true]
        exact EnvOK.cons x info' a0 n' rest _ σ0 env0 hv' (hr.frame hm)
          (Cnt.ext fun b => by simp; omega)
    · have hb : (x == y) = false := beq_false_of_ne hxy
      simp [List.lookup, hb] at hl
      obtain ⟨a, n, ctx, hel, hvk, he, hcl⟩ := ih hn.2 hl
      refine ⟨a, n, Cnt.one a0 + nh + ctx, by simp [List.lookup, hb, hel], hvk, ?_, ?_⟩
      · subst htot he
        exact Cnt.ext fun b => by simp; omega
      · intro m' info' n' hm hv'
        rw [AState.update_cons]
        simp only [Ne.symm hxy, ite_false]
        refine EnvOK.cons y i a0 nh _ _ _ env0 (hv.frame fun b hb => hm b ?_)
          (hcl m' info' n' (fun b hb => hm b ?_) hv') ?_
        · simp at hb ⊢; omega
        · simp; omega
        · exact Cnt.ext fun b => by simp; omega

theorem EnvOK.cons_inv {m : Mem} {x : Var} {info : VarInfo} {σ : AState} {a : Addr}
    {env : List (Var × Addr)} {e : Cnt} (h : EnvOK m ((x, info) :: σ) ((x, a) :: env) e) :
    ∃ n rest, VarOK m info a n ∧ EnvOK m σ env rest ∧ e = Cnt.one a + n + rest := by
  cases h with
  | cons _ _ _ n rest _ _ _ hv hr htot => exact ⟨n, rest, hv, hr, htot⟩

theorem VarOK.join_left {m : Mem} {a : Addr} {n : Cnt} {ia ib : VarInfo} (l : List Loan)
    (h : VarOK m ia a n) :
    VarOK m { ty := ia.ty, init := ia.init.join ib.init, loans := l } a n := by
  obtain ⟨v, hv, hk⟩ := h
  refine ⟨v, hv, ?_⟩
  cases hi : ia.init <;> cases hj : ib.init <;> simp only [hi] at hk <;>
    simp [Init.join, hk]
  all_goals first | exact hk | exact Or.inl hk | exact Or.inr hk

theorem AState.update_const (σ : AState) (x : Var) (i : VarInfo) (f : VarInfo → VarInfo)
    (hn : NodupKeys σ) (hl : σ.lookup x = some i) :
    AState.update σ x f = AState.update σ x (fun _ => f i) := by
  induction σ with
  | nil => simp [List.lookup] at hl
  | cons e rest ih =>
    obtain ⟨y, j⟩ := e
    unfold NodupKeys at hn
    simp only [List.map_cons, List.nodup_cons] at hn
    by_cases hxy : x = y
    · subst hxy
      simp [List.lookup] at hl
      subst hl
      rw [AState.update_cons, AState.update_cons, AState.update_of_not_mem rest x _ hn.1,
        AState.update_of_not_mem rest x _ hn.1]
    · have hb : (x == y) = false := beq_false_of_ne hxy
      simp [List.lookup, hb] at hl
      rw [AState.update_cons, AState.update_cons, ih hn.2 hl]
      simp [Ne.symm hxy]

theorem AState.update_self (σ : AState) (x : Var) (info : VarInfo) (hn : NodupKeys σ)
    (hl : σ.lookup x = some info) : AState.update σ x (fun _ => info) = σ := by
  induction σ with
  | nil => simp [List.lookup] at hl
  | cons e rest ih =>
    obtain ⟨y, i⟩ := e
    unfold NodupKeys at hn
    simp only [List.map_cons, List.nodup_cons] at hn
    by_cases hxy : x = y
    · subst hxy
      simp [List.lookup] at hl
      subst hl
      rw [AState.update_cons, AState.update_of_not_mem rest x _ hn.1]
      simp
    · have hb : (x == y) = false := beq_false_of_ne hxy
      simp [List.lookup, hb] at hl
      rw [AState.update_cons, ih hn.2 hl]
      simp [Ne.symm hxy]

theorem EnvOK.replace {m : Mem} {σ : AState} {env : List (Var × Addr)} {e : Cnt}
    (h : EnvOK m σ env e) (hn : NodupKeys σ) {x : Var} {info : VarInfo}
    (hl : σ.lookup x = some info) :
    ∃ a n ctx, env.lookup x = some a ∧ VarOK m info a n ∧ e = ctx + Cnt.one a + n ∧
      ∀ (m' : Mem) (n' : Cnt), (∀ b, 0 < ctx b → m' b = m b) → VarOK m' info a n' →
        EnvOK m' σ env (ctx + Cnt.one a + n') := by
  obtain ⟨a, n, ctx, hel, hv, he, hcl⟩ := h.split hn hl
  refine ⟨a, n, ctx, hel, hv, he, fun m' n' hm hv' => ?_⟩
  have := hcl m' info n' hm hv'
  rwa [AState.update_self σ x info hn hl] at this

theorem EnvOK.update_keep {m : Mem} {env : List (Var × Addr)} {e : Cnt} (x : Var)
    (f : VarInfo → VarInfo) (hf : ∀ j, (f j).ty = j.ty ∧ (f j).init = j.init) :
    ∀ {σ : AState}, EnvOK m σ env e → EnvOK m (AState.update σ x f) env e := by
  intro σ h
  induction h with
  | nil => exact EnvOK.nil
  | cons y info a n rest total σ env hv hr htot ih =>
    rw [AState.update_cons]
    by_cases hxy : y = x
    · simp only [hxy, ite_true]
      refine EnvOK.cons x (f info) a n rest total _ env ?_ ih htot
      obtain ⟨v, hm, hk⟩ := hv
      refine ⟨v, hm, ?_⟩
      rw [(hf info).1, (hf info).2]
      exact hk
    · simp only [hxy, ite_false]
      exact EnvOK.cons y info a n rest total _ env hv ih htot

end MosaicCore
