import MosaicCore.Proofs.StmtLet

namespace MosaicCore

def AState.keys (σ : AState) : List Var := σ.map Prod.fst

theorem update_keys (σ : AState) (x : Var) (f : VarInfo → VarInfo) :
    (AState.update σ x f).map Prod.fst = σ.map Prod.fst := by
  induction σ with
  | nil => rfl
  | cons e rest ih =>
    obtain ⟨y, i⟩ := e
    rw [AState.update_cons]
    by_cases h : y = x <;> simp [h, ih]

theorem join_keys : ∀ {a b σ' : AState}, joinStates a b = .ok σ' → σ'.map Prod.fst = a.map Prod.fst
  | [], [], σ', h => by
    simp [joinStates, pure, Except.pure] at h
    subst h; rfl
  | (x, ia) :: as, (y, ib) :: bs, σ', h => by
    obtain ⟨hxy, i, rs, hi, hr, rfl⟩ := joinStates_inv h
    simp [join_keys hr]
  | [], _ :: _, _, h => by simp [joinStates, throw, throwThe, MonadExceptOf.throw] at h
  | _ :: _, [], _, h => by simp [joinStates, throw, throwThe, MonadExceptOf.throw] at h

theorem filter_head_keys {σ0 : AState} {x : Var} {i : VarInfo} (h : x ∉ σ0.map Prod.fst) :
    ((x, i) :: σ0).filter (fun (y, _) => y != x) = σ0 := by
  simp only [List.filter_cons]
  have : (x != x) = false := by simp
  simp only [this, Bool.false_eq_true, ↓reduceIte]
  apply List.filter_eq_self.mpr
  intro e he
  obtain ⟨y, j⟩ := e
  have : y ≠ x := fun hh => h (by rw [← hh]; exact List.mem_map_of_mem (f := Prod.fst) he)
  simp [this]

mutual

theorem expr_keys (sigs : List Sig) :
    ∀ (e : Expr) (σ : AState) (live : List Var) (held : List Loan) (tr : Typed),
      checkExpr sigs σ live held e = .ok tr → e.noBorrow = true →
      tr.state.map Prod.fst = σ.map Prod.fst
  | .unit, σ, live, held, tr, h, _ => by
    simp only [checkExpr, pure_ok] at h; subst h; rfl
  | .int k, σ, live, held, tr, h, _ => by
    simp only [checkExpr, pure_ok] at h; subst h; rfl
  | .openResource, σ, live, held, tr, h, _ => by
    simp only [checkExpr, pure_ok] at h; subst h; rfl
  | .copy p, σ, live, held, tr, h, _ => by
    obtain ⟨_, _, _, _, _, hst⟩ := copy_inv sigs σ live held p tr h
    rw [hst]
  | .move p, σ, live, held, tr, h, _ => by
    obtain ⟨x, i, _, _, _, _, hst⟩ := move_inv sigs σ live held p tr h
    rw [hst, update_keys]
  | .borrow _ _, σ, live, held, tr, h, hb => by simp [Expr.noBorrow] at hb
  | .alloc inner, σ, live, held, tr, h, hb => by
    obtain ⟨t, ht, _, hst⟩ := alloc_inv sigs σ live held inner tr h
    rw [hst]
    exact expr_keys sigs inner σ live held t ht hb
  | .pair left right, σ, live, held, tr, h, hb => by
    obtain ⟨a, b, ha, hb', _, hst⟩ := pair_inv sigs σ live held left right tr h
    simp only [Expr.noBorrow, Bool.and_eq_true] at hb
    rw [hst, expr_keys sigs right a.state live _ b hb' hb.2,
      expr_keys sigs left σ _ held a ha hb.1]
  | .call callee args, σ, live, held, tr, h, hb => by
    obtain ⟨sig, lists, σ', _, _, _, hc, hst⟩ := call_inv sigs σ live held callee args tr h
    simp only [Expr.noBorrow] at hb
    rw [hst]
    exact args_keys sigs args sig.params σ live held lists σ' hc hb

theorem args_keys (sigs : List Sig) :
    ∀ (es : List Expr) (tys : List Ty) (σ : AState) (live : List Var) (held : List Loan)
      (lists : List (List Loan)) (σ' : AState),
      checkArgs sigs σ live held es tys = .ok (lists, σ') → Expr.listNoBorrow es = true →
      σ'.map Prod.fst = σ.map Prod.fst
  | [], tys, σ, live, held, lists, σ', h, hb => by
    rcases args_inv sigs σ live held [] tys lists σ' h with ⟨_, _, hσ⟩ | ⟨e, es', t, ts', a, lists', σ2, hes, _⟩
    · rw [hσ]
    · simp at hes
  | e :: es', tys, σ, live, held, lists, σ', h, hb => by
    rcases args_inv sigs σ live held (e :: es') tys lists σ' h with
      ⟨hes, _⟩ | ⟨e0, es0, t, ts, a, lists', σ2, hes, hts, ha, hty, hr, hσ⟩
    · simp at hes
    · obtain ⟨rfl, rfl⟩ := List.cons.inj hes
      subst hts hσ
      simp only [Expr.listNoBorrow, Bool.and_eq_true] at hb
      rw [args_keys sigs es' ts a.state live _ lists' σ' hr hb.2,
        expr_keys sigs e σ _ held a ha hb.1]

end

theorem stmt_keys (sigs : List Sig) :
    ∀ (s : Stmt) (σ : AState) (live : List Var) (σ' : AState),
      checkStmt sigs σ live s = .ok σ' → s.noBorrow = true →
      σ'.map Prod.fst = σ.map Prod.fst
  | .skip, σ, live, σ', h, _ => by
    unfold checkStmt at h
    rw [← pure_ok.mp h.symm]
  | .seq a b, σ, live, σ', h, hb => by
    obtain ⟨σ1, h1, h2⟩ := seq_inv h
    simp only [Stmt.noBorrow, Bool.and_eq_true] at hb
    rw [stmt_keys sigs b σ1 live σ' h2 hb.2, stmt_keys sigs a σ _ σ1 h1 hb.1]
  | .letIn x init body, σ, live, σ', h, hb => by
    obtain ⟨hnone, t, ht, σ1, hbc, hexit⟩ := letIn_inv h
    simp only [Stmt.noBorrow, Bool.and_eq_true] at hb
    have hk := stmt_keys sigs body _ live σ1 hbc hb.2
    simp only [List.map_cons] at hk
    rw [expr_keys sigs init σ _ [] t ht hb.1] at hk
    obtain ⟨info, hl, _, rfl⟩ := exitVar_inv hexit
    cases σ1 with
    | nil => simp at hk
    | cons e rest =>
      obtain ⟨y, i⟩ := e
      simp only [List.map_cons, List.cons.injEq] at hk
      obtain ⟨rfl, hk2⟩ := hk
      have hx : y ∉ rest.map Prod.fst := by
        rw [hk2]; exact lookup_none_not_mem (by simpa using hnone)
      rw [filter_head_keys hx, hk2]
  | .assign target value, σ, live, σ', h, hb => by
    simp only [Stmt.noBorrow] at hb
    have h' : checkAssign sigs σ live target value = .ok σ' := by
      unfold checkStmt at h; exact h
    by_cases hv : ∃ x, target = .var x
    · obtain ⟨x, rfl⟩ := hv
      obtain ⟨t, i, ht, _, _, _, rfl⟩ := assign_var_inv h'
      rw [update_keys, expr_keys sigs value σ _ [] t ht hb]
    · have hv' : ∀ x, target ≠ .var x := fun x e => hv ⟨x, e⟩
      obtain ⟨t, info, ht, _, _, _, _, hσ'⟩ := assign_place_inv hv' h'
      have := expr_keys sigs value σ _ [] t ht hb
      rcases hσ' with rfl | ⟨L, rfl⟩
      · exact this
      · rw [update_keys, this]
  | .cond test t e, σ, live, σ', h, hb => by
    obtain ⟨info, a, b, _, _, _, hta, htb, hj⟩ := cond_inv h
    simp only [Stmt.noBorrow, Bool.and_eq_true] at hb
    rw [join_keys hj, stmt_keys sigs t σ live a hta hb.1]
  | .repeatN n body, σ, live, σ', h, hb => by
    simp only [Stmt.noBorrow] at hb
    induction n generalizing σ with
    | zero => rw [repeat_zero_inv h]
    | succ n ih =>
      obtain ⟨σ1, h1, h2⟩ := repeat_succ_inv h
      rw [ih σ1 h2, stmt_keys sigs body σ _ σ1 h1 hb]
  | .consume target, σ, live, σ', h, _ => by
    obtain ⟨x, i, _, _, _, _, rfl⟩ := consume_inv h
    rw [update_keys]
  | .ret _, σ, live, σ', h, _ => by
    unfold checkStmt at h
    simp [throw, throwThe, MonadExceptOf.throw] at h

end MosaicCore
