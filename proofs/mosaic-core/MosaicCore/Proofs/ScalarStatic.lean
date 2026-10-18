import MosaicCore.Proofs.ScalarEnv

namespace MosaicCore

def AllAvail (σ : AState) : Prop := ∀ y i, σ.lookup y = some i → i.init = Init.avail

theorem scalar_state (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) :
    ∀ (e : Expr) (t : Typed), e.scalar = true → checkExpr sigs σ live held e = .ok t →
      t.state = σ
  | .int k, t, _, h => by
    simp only [checkExpr, pure_ok] at h
    subst h
    rfl
  | .copy (.var y), t, _, h => (copy_var_inv sigs σ live held y t h).choose_spec.2.2.2.2.1
  | .borrow m (.var y), t, _, h =>
    (borrow_var_inv sigs σ live held m y t h).choose_spec.2.2.2.2.1
  | .copy (.deref (.var y)), t, _, h =>
    (copy_inv sigs σ live held (.deref (.var y)) t h).choose_spec.2.2.2.2
  | .borrow m (.deref (.var y)), t, _, h =>
    (borrow_inv sigs σ live held m (.deref (.var y)) t h).choose_spec.2.2.2.1
  | .unit, _, hs, _ => by simp [Expr.scalar] at hs
  | .openResource, _, hs, _ => by simp [Expr.scalar] at hs
  | .copy (.fst _), _, hs, _ => by simp [Expr.scalar] at hs
  | .copy (.snd _), _, hs, _ => by simp [Expr.scalar] at hs
  | .copy (.deref (.fst _)), _, hs, _ => by simp [Expr.scalar] at hs
  | .copy (.deref (.snd _)), _, hs, _ => by simp [Expr.scalar] at hs
  | .copy (.deref (.deref _)), _, hs, _ => by simp [Expr.scalar] at hs
  | .move _, _, hs, _ => by simp [Expr.scalar] at hs
  | .borrow _ (.fst _), _, hs, _ => by simp [Expr.scalar] at hs
  | .borrow _ (.snd _), _, hs, _ => by simp [Expr.scalar] at hs
  | .borrow _ (.deref (.fst _)), _, hs, _ => by simp [Expr.scalar] at hs
  | .borrow _ (.deref (.snd _)), _, hs, _ => by simp [Expr.scalar] at hs
  | .borrow _ (.deref (.deref _)), _, hs, _ => by simp [Expr.scalar] at hs
  | .alloc _, _, hs, _ => by simp [Expr.scalar] at hs
  | .pair _ _, _, hs, _ => by simp [Expr.scalar] at hs
  | .call _ _, _, hs, _ => by simp [Expr.scalar] at hs

theorem filter_lookup {x : Var} {σ : AState} {y : Var} {i : VarInfo}
    (h : (σ.filter fun (z, _) => z != x).lookup y = some i) : σ.lookup y = some i ∧ y ≠ x := by
  induction σ with
  | nil => simp at h
  | cons e rest ih =>
    obtain ⟨z, j⟩ := e
    by_cases hz : z = x
    · subst hz
      simp only [List.filter_cons, bne_self_eq_false, Bool.false_eq_true, ite_false] at h
      obtain ⟨h1, h2⟩ := ih h
      have hb : (y == z) = false := beq_false_of_ne h2
      exact ⟨by simpa [List.lookup, hb] using h1, h2⟩
    · have hp : (z != x) = true := by simpa using hz
      simp only [List.filter_cons, hp, ite_true] at h
      by_cases hyz : y = z
      · subst hyz
        simp [List.lookup] at h
        subst h
        exact ⟨by simp [List.lookup], hz⟩
      · have hb : (y == z) = false := beq_false_of_ne hyz
        simp only [List.lookup, hb] at h ⊢
        exact ih h

theorem AllAvail.filter {x : Var} {σ : AState} (h : AllAvail σ) :
    AllAvail (σ.filter fun (z, _) => z != x) := fun y i hl => h y i (filter_lookup hl).1

theorem AllAvail.cons {σ : AState} (h : AllAvail σ) (x : Var) (i : VarInfo)
    (hi : i.init = Init.avail) : AllAvail ((x, i) :: σ) := by
  intro y j hl
  by_cases hyx : y = x
  · subst hyx
    simp [List.lookup] at hl
    subst hl
    exact hi
  · rw [lookup_cons_ne x y _ _ hyx] at hl
    exact h y j hl

theorem AllAvail.update {σ : AState} (h : AllAvail σ) (x : Var) (loans : List Loan) :
    AllAvail (σ.update x fun j => { j with init := Init.avail, loans := loans }) := by
  intro y j hl
  rw [update_lookup] at hl
  obtain ⟨j0, hj0, hjj⟩ := Option.map_eq_some_iff.mp hl
  by_cases hyx : y = x
  · simp only [hyx, ite_true] at hjj
    subst hjj
    rfl
  · simp only [hyx, ite_false] at hjj
    subst hjj
    exact h y j0 hj0

theorem joinInfo_props {a b i : VarInfo} (h : joinInfo a b = .ok i) :
    i.ty = a.ty ∧ b.ty = a.ty ∧ i.loans = unionLoans a.loans b.loans ∧
      i.init = Init.join a.init b.init := by
  unfold joinInfo at h
  simp only [Except.bind_eq_ok', require_ok, pure_ok] at h
  obtain ⟨_, hty, _, _, rfl⟩ := h
  exact ⟨rfl, (by simpa using hty : _ = _).symm, rfl, rfl⟩

theorem joinStates_struct :
    ∀ {a b σ' : AState}, joinStates a b = .ok σ' →
      σ'.map Prod.fst = a.map Prod.fst ∧ b.map Prod.fst = a.map Prod.fst ∧
        ∀ y i, σ'.lookup y = some i → ∃ ia ib, a.lookup y = some ia ∧ b.lookup y = some ib ∧
          joinInfo ia ib = .ok i
  | [], [], σ', h => by
    simp only [joinStates, pure_ok] at h
    subst h
    simp
  | (x, a) :: as, (y, b) :: bs, σ', h => by
    unfold joinStates at h
    simp only [Except.bind_eq_ok', require_ok, pure_ok] at h
    obtain ⟨_, hxy, i, hi, rest, hrest, rfl⟩ := h
    have hxy' : x = y := by simpa using hxy
    subst hxy'
    obtain ⟨hk, hk2, hl⟩ := joinStates_struct hrest
    refine ⟨by simp [hk], by simp [hk2], fun z j hz => ?_⟩
    by_cases hzx : z = x
    · subst hzx
      simp [List.lookup] at hz
      subst hz
      exact ⟨a, b, by simp [List.lookup], by simp [List.lookup], hi⟩
    · rw [lookup_cons_ne x z _ _ hzx] at hz
      obtain ⟨ia, ib, h1, h2, h3⟩ := hl z j hz
      exact ⟨ia, ib, by rw [lookup_cons_ne x z _ _ hzx]; exact h1,
        by rw [lookup_cons_ne x z _ _ hzx]; exact h2, h3⟩
  | [], _ :: _, σ', h => by simp [joinStates, throw, throwThe, MonadExceptOf.throw] at h
  | _ :: _, [], σ', h => by simp [joinStates, throw, throwThe, MonadExceptOf.throw] at h

theorem AllAvail.join {a b σ' : AState} (ha : AllAvail a) (hb : AllAvail b)
    (h : joinStates a b = .ok σ') : AllAvail σ' := by
  intro y i hl
  obtain ⟨_, _, hs⟩ := joinStates_struct h
  obtain ⟨ia, ib, h1, h2, h3⟩ := hs y i hl
  rw [(joinInfo_props h3).2.2.2, ha y ia h1, hb y ib h2]
  rfl

theorem check_avail_repeat (sigs : List Sig) (body : Stmt)
    (hbody : ∀ σ live σ', checkStmt sigs σ live body = .ok σ' → AllAvail σ → AllAvail σ') :
    ∀ (n : Nat) (σ : AState) (live : List Var) (σ' : AState),
      checkStmt sigs σ live (.repeatN n body) = .ok σ' → AllAvail σ → AllAvail σ'
  | 0, σ, live, σ', h, hA => by
    rw [repeat_zero_inv h]
    exact hA
  | n + 1, σ, live, σ', h, hA => by
    obtain ⟨σ1, h1, h2⟩ := repeat_succ_inv h
    exact check_avail_repeat sigs body hbody n σ1 live σ' h2 (hbody σ _ σ1 h1 hA)

theorem check_avail (sigs : List Sig) :
    ∀ (s : Stmt) (σ : AState) (live : List Var) (σ' : AState), s.scalar = true →
      checkStmt sigs σ live s = .ok σ' → AllAvail σ → AllAvail σ'
  | .skip, σ, live, σ', _, h, hA => by
    have : σ' = σ := by
      unfold checkStmt at h
      exact (pure_ok.mp h.symm)
    subst this
    exact hA
  | .seq a b, σ, live, σ', hs, h, hA => by
    obtain ⟨σ1, h1, h2⟩ := seq_inv h
    simp only [Stmt.scalar, Bool.and_eq_true] at hs
    exact check_avail sigs b σ1 live σ' hs.2 h2 (check_avail sigs a σ _ σ1 hs.1 h1 hA)
  | .letIn x init body, σ, live, σ', hs, h, hA => by
    obtain ⟨_, t, ht, σ1, hb, hx⟩ := letIn_inv h
    simp only [Stmt.scalar, Bool.and_eq_true] at hs
    have hst := scalar_state sigs σ _ [] init t hs.1 ht
    rw [hst] at hb
    have hA1 := check_avail sigs body _ live σ1 hs.2 hb (hA.cons x _ rfl)
    obtain ⟨info, _, _, rfl⟩ := exitVar_inv hx
    exact hA1.filter
  | .assign (.var x) value, σ, live, σ', hs, h, hA => by
    have h' : checkAssign sigs σ live (.var x) value = .ok σ' := by
      unfold checkStmt at h
      exact h
    obtain ⟨t, i, ht, _, _, _, rfl⟩ := assign_var_inv h'
    have hst := scalar_state sigs σ _ [] value t (by simpa [Stmt.scalar] using hs) ht
    rw [hst]
    exact hA.update x _
  | .cond (.var x) t e, σ, live, σ', hs, h, hA => by
    obtain ⟨info, a, b, _, _, _, ha, hb, hj⟩ := cond_inv h
    simp only [Stmt.scalar, Bool.and_eq_true] at hs
    exact (check_avail sigs t σ live a hs.1 ha hA).join (check_avail sigs e σ live b hs.2 hb hA) hj
  | .repeatN n body, σ, live, σ', hs, h, hA => by
    simp only [Stmt.scalar] at hs
    exact check_avail_repeat sigs body
      (fun σ1 l σ2 hc hA1 => check_avail sigs body σ1 l σ2 hs hc hA1) n σ live σ' h hA
  | .assign (.fst _) _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .assign (.snd _) _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .assign (.deref (.var x)) value, σ, live, σ', hs, h, hA => by
    have h' : checkAssign sigs σ live (.deref (.var x)) value = .ok σ' := by
      unfold checkStmt at h
      exact h
    obtain ⟨t, info, ht, _, _, _, _, hresult⟩ := assign_place_inv (by intro y; simp) h'
    have hst := scalar_state sigs σ _ [] value t (by simpa [Stmt.scalar] using hs) ht
    rw [hst] at hresult
    rcases hresult with rfl | ⟨loans, rfl⟩
    · exact hA
    · intro y j hj
      rw [update_lookup] at hj
      obtain ⟨j0, hj0, hjj⟩ := Option.map_eq_some_iff.mp hj
      by_cases hy : y = info.root
      · simp only [hy, ite_true] at hjj
        subst hjj
        exact hA y j0 hj0
      · simp only [hy, ite_false] at hjj
        subst hjj
        exact hA y j0 hj0
  | .assign (.deref (.fst _)) _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .assign (.deref (.snd _)) _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .assign (.deref (.deref _)) _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .cond (.fst _) _ _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .cond (.snd _) _ _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .cond (.deref _) _ _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .tryEnum _ _ _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .whileLoop _ _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .deferIn _ _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .errDeferIn _ _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .consume _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs
  | .ret _, _, _, _, hs, _, _ => by simp [Stmt.scalar] at hs

theorem SInv.refine {σ σ' : AState} {L : List Var} {c : Config} (h : SInv σ L c)
    (hk : σ'.map Prod.fst = σ.map Prod.fst)
    (hl : ∀ y i', σ'.lookup y = some i' → ∃ i, σ.lookup y = some i ∧ i'.ty = i.ty ∧
      i'.init = Init.avail ∧ ∀ l ∈ i.loans, l ∈ i'.loans) : SInv σ' L c := by
  have hlook : ∀ y i, σ.lookup y = some i → ∃ i', σ'.lookup y = some i' := by
    intro y i hy
    apply lookup_some_of_key
    rw [hk]
    exact key_of_lookup _ _ _ hy
  refine ⟨by rw [hk]; exact h.keys, by rw [hk]; exact h.nodup, h.addrs, ?_, ?_, h.cells, h.fresh⟩
  · intro y i' a hy hea
    obtain ⟨i, hi, hty, hinit, _⟩ := hl y i' hy
    obtain ⟨_, hk⟩ := h.vals y i a hi hea
    refine ⟨hinit, ?_⟩
    rw [hty]
    exact hk
  · intro y hyL a v hea hv
    obtain ⟨i, hi⟩ := h.info hea
    obtain ⟨i', hi'⟩ := hlook y i hi
    obtain ⟨i2, hi2, _, _, hsub⟩ := hl y i' hi'
    rw [hi] at hi2
    cases hi2
    have hc := h.cover y hyL a v hea hv
    apply (hc.mono (fun l hl' => by
      simpa [AState.loansOf, hi, hi'] using hsub l (by simpa [AState.loansOf, hi] using hl'))).transport
      (fun _ _ h => h)
    intro z j hz hjt
    obtain ⟨j', hj'⟩ := hlook z j hz
    obtain ⟨j0, hj0, hty, _, _⟩ := hl z j' hj'
    rw [hz] at hj0
    cases hj0
    exact ⟨j', hj', hty.trans hjt⟩

end MosaicCore
