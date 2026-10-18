import MosaicCore.Proofs.CheckInv

namespace MosaicCore

theorem seq_inv {sigs : List Sig} {σ σ' : AState} {live : List Var} {a b : Stmt}
    (h : checkStmt sigs σ live (.seq a b) = .ok σ') :
    ∃ σ1, checkStmt sigs σ (b.vars ++ live) a = .ok σ1 ∧ checkStmt sigs σ1 live b = .ok σ' := by
  unfold checkStmt at h
  simp only [Except.bind_eq_ok'] at h
  exact h

theorem repeat_zero_inv {sigs : List Sig} {σ σ' : AState} {live : List Var} {body : Stmt}
    (h : checkStmt sigs σ live (.repeatN 0 body) = .ok σ') : σ' = σ := by
  unfold checkStmt at h
  simp only [pure_ok] at h
  exact h.symm

theorem repeat_succ_inv {sigs : List Sig} {σ σ' : AState} {live : List Var} {body : Stmt} {n : Nat}
    (h : checkStmt sigs σ live (.repeatN (n + 1) body) = .ok σ') :
    ∃ σ1, checkStmt sigs σ (body.vars ++ live) body = .ok σ1 ∧
      checkStmt sigs σ1 live (.repeatN n body) = .ok σ' := by
  unfold checkStmt at h
  simp only [Except.bind_eq_ok'] at h
  exact h

theorem cond_inv {sigs : List Sig} {σ σ' : AState} {live : List Var} {test : Place}
    {t e : Stmt} (h : checkStmt sigs σ live (.cond test t e) = .ok σ') :
    ∃ info a b, analyze σ test = .ok info ∧ (∃ i, σ.lookup info.root = some i ∧ i.init = .avail) ∧
      info.ty = .int ∧ checkStmt sigs σ live t = .ok a ∧ checkStmt sigs σ live e = .ok b ∧
      joinStates a b = .ok σ' := by
  unfold checkStmt at h
  simp only [Except.bind_eq_ok', requireAvail_ok, require_ok, requireFree_ok] at h
  obtain ⟨info, ha, _, hav, _, hty, _, _, a, hta, b, htb, hj⟩ := h
  exact ⟨info, a, b, ha, hav, by simpa using hty, hta, htb, hj⟩

theorem matchEnum_inv {sigs : List Sig} {σ σ' : AState} {live : List Var}
    {x y z : Var} {lt rt : Stmt}
    (h : checkStmt sigs σ live (.matchEnum x y lt z rt) = .ok σ') :
    ∃ (i : VarInfo) (lty rty : Ty) (σL a σR b : AState),
      σ.lookup x = some i ∧ i.ty = Ty.enum lty rty ∧ i.init = Init.avail ∧
      (!lty.hasBorrow && !rty.hasBorrow) = true ∧ (lty.wellFormed && rty.wellFormed) = true ∧
      (lty.isCopy && rty.isCopy) = true ∧
      (σ.lookup y).isNone = true ∧ (σ.lookup z).isNone = true ∧
      loansConflict σ live [] Mode.exclusive [⟨Root.frame x, []⟩] none = false ∧
      checkStmt sigs ((y, ⟨lty, Init.avail, []⟩) ::
        σ.update x (fun j => { j with init := Init.moved, loans := [] })) live lt = .ok σL ∧
      exitVar σL live [] y = .ok a ∧
      checkStmt sigs ((z, ⟨rty, Init.avail, []⟩) ::
        σ.update x (fun j => { j with init := Init.moved, loans := [] })) live rt = .ok σR ∧
      exitVar σR live [] z = .ok b ∧ joinStates a b = .ok σ' := by
  unfold checkStmt at h
  simp only [bind, Except.bind] at h
  cases hx : σ.lookup x with
  | none => simp [hx, throw, throwThe, MonadExceptOf.throw] at h
  | some i =>
    simp only [hx] at h
    cases hty : i.ty with
    | enum lty rty =>
      simp only [hty] at h
      simp only [require, throw, throwThe, MonadExceptOf.throw, pure, Except.pure] at h
      cases h1 : (i.init == Init.avail) with
      | false => simp [h1] at h
      | true =>
        simp only [h1, ite_true] at h
        cases h2 : (!loansConflict σ live [] Mode.exclusive [⟨Root.frame x, []⟩] none) with
        | false => simp [h2] at h
        | true =>
          simp only [h2, ite_true] at h
          cases h3 : (!lty.hasBorrow && !rty.hasBorrow) with
          | false => simp [h3] at h
          | true =>
            simp only [h3, ite_true] at h
            cases h4 : (lty.wellFormed && rty.wellFormed) with
            | false => simp [h4] at h
            | true =>
              simp only [h4, ite_true] at h
              cases h5 : (lty.isCopy && rty.isCopy) with
              | false => simp [h5] at h
              | true =>
                simp only [h5, ite_true] at h
                cases h6 : ((σ.lookup y).isNone && (σ.lookup z).isNone) with
                | false => simp [h6] at h
                | true =>
                  simp only [h6, ite_true] at h
                  cases hL : checkStmt sigs ((y, ⟨lty, Init.avail, []⟩) ::
                      σ.update x (fun j => { j with init := Init.moved, loans := [] }))
                      live lt with
                  | error e => simp [hL] at h
                  | ok σL =>
                    simp only [hL] at h
                    cases hA : exitVar σL live [] y with
                    | error e => simp [hA] at h
                    | ok a =>
                      simp only [hA] at h
                      cases hR : checkStmt sigs ((z, ⟨rty, Init.avail, []⟩) ::
                          σ.update x (fun j => { j with init := Init.moved, loans := [] }))
                          live rt with
                      | error e => simp [hR] at h
                      | ok σR =>
                        simp only [hR] at h
                        cases hB : exitVar σR live [] z with
                        | error e => simp [hB] at h
                        | ok b =>
                          simp only [hB] at h
                          have hj : joinStates a b = .ok σ' := by
                            simpa using h
                          have h6' := h6
                          simp only [Bool.and_eq_true] at h6'
                          exact ⟨i, lty, rty, σL, a, σR, b, rfl, hty, by simpa using h1,
                            h3, h4, h5, by simpa using h6'.1, by simpa using h6'.2,
                            by simpa using h2, hL, hA, hR, hB, hj⟩
    | unit =>
      simp only [hty] at h
      simp only [require, throw, throwThe, MonadExceptOf.throw] at h
      repeat' split at h
      all_goals simp_all
    | int =>
      simp only [hty] at h
      simp only [require, throw, throwThe, MonadExceptOf.throw] at h
      repeat' split at h
      all_goals simp_all
    | lin =>
      simp only [hty] at h
      simp only [require, throw, throwThe, MonadExceptOf.throw] at h
      repeat' split at h
      all_goals simp_all
    | box _ =>
      simp only [hty] at h
      simp only [require, throw, throwThe, MonadExceptOf.throw] at h
      repeat' split at h
      all_goals simp_all
    | pair _ _ =>
      simp only [hty] at h
      simp only [require, throw, throwThe, MonadExceptOf.throw] at h
      repeat' split at h
      all_goals simp_all
    | sharedRef _ =>
      simp only [hty] at h
      simp only [require, throw, throwThe, MonadExceptOf.throw] at h
      repeat' split at h
      all_goals simp_all
    | mutRef _ =>
      simp only [hty] at h
      simp only [require, throw, throwThe, MonadExceptOf.throw] at h
      repeat' split at h
      all_goals simp_all

theorem consume_inv {sigs : List Sig} {σ σ' : AState} {live : List Var} {target : Place}
    (h : checkStmt sigs σ live (.consume target) = .ok σ') :
    ∃ x i, target = .var x ∧ σ.lookup x = some i ∧ i.init = .avail ∧ i.ty.hasLinear = true ∧
      σ' = σ.update x (fun j => { j with init := Init.moved, loans := [] }) := by
  unfold checkStmt at h
  simp only [Except.bind_eq_ok', requireAvail_ok, require_ok, requireFree_ok, wholeVar_ok,
    pure_ok] at h
  obtain ⟨x, hp, info, ha, _, ⟨i, hl, hi⟩, _, hlin, _, _, hres⟩ := h
  subst hp
  simp only [analyze, hl, pure_ok] at ha
  subst ha
  exact ⟨x, i, rfl, hl, hi, hlin, hres.symm⟩

theorem exitVar_inv {σ σ' : AState} {live : List Var} {ghost : List Loan} {x : Var}
    (h : exitVar σ live ghost x = .ok σ') :
    ∃ info, σ.lookup x = some info ∧
      ((info.init = .avail ∨ info.init = .maybe) → info.ty.hasLinear = false) ∧
      σ' = σ.filter (fun (y, _) => y != x) := by
  unfold exitVar at h
  cases hl : σ.lookup x with
  | none => simp [hl, throw, throwThe, MonadExceptOf.throw] at h
  | some info =>
    simp only [hl, Except.bind_eq_ok', require_ok, pure_ok] at h
    obtain ⟨_, hlin, _, _, _, _, rfl⟩ := h
    refine ⟨info, rfl, fun hi => ?_, rfl⟩
    rcases hi with hi | hi <;> simpa [hi] using hlin

theorem letIn_inv {sigs : List Sig} {σ σ' : AState} {live : List Var} {x : Var} {init : Expr}
    {body : Stmt} (h : checkStmt sigs σ live (.letIn x init body) = .ok σ') :
    (σ.lookup x).isNone = true ∧ ∃ t, checkExpr sigs σ (body.vars ++ live) [] init = .ok t ∧
      ∃ σ1, checkStmt sigs ((x, ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩) :: t.state) live body =
        .ok σ1 ∧ exitVar σ1 live [] x = .ok σ' := by
  unfold checkStmt at h
  simp only [Except.bind_eq_ok', require_ok] at h
  obtain ⟨_, hnone, t, ht, σ1, hb, hx⟩ := h
  exact ⟨hnone, t, ht, σ1, hb, hx⟩

theorem assign_var_inv {sigs : List Sig} {σ σ' : AState} {live : List Var} {x : Var}
    {value : Expr} (h : checkAssign sigs σ live (.var x) value = .ok σ') :
    ∃ t i, checkExpr sigs σ (x :: live) [] value = .ok t ∧ t.state.lookup x = some i ∧
      i.ty = t.ty ∧
      (((i.init = .avail ∨ i.init = .maybe) → i.ty.hasLinear = false)) ∧
      σ' = t.state.update x (fun j => { j with init := Init.avail, loans := loansFor i.ty t.loans }) := by
  unfold checkAssign at h
  simp only [Except.bind_eq_ok'] at h
  obtain ⟨t, ht, info, ha, h⟩ := h
  simp only [analyze] at ha
  cases hl : t.state.lookup x with
  | none => simp [hl, throw, throwThe, MonadExceptOf.throw] at ha
  | some i =>
    simp only [hl, pure_ok] at ha
    subst ha
    simp only [hl, Except.bind_eq_ok', require_ok, requireFree_ok, pure_ok] at h
    obtain ⟨_, hty, _, _, _, _, _, hlin, hres⟩ := h
    refine ⟨t, i, ht, hl, by simpa using hty, fun hi => ?_, hres.symm⟩
    rcases hi with hi | hi <;> simpa [hi] using hlin

theorem assign_place_inv {sigs : List Sig} {σ σ' : AState} {live : List Var} {target : Place}
    {value : Expr} (hv : ∀ x, target ≠ .var x)
    (h : checkAssign sigs σ live target value = .ok σ') :
    ∃ t info, checkExpr sigs σ (target.root :: live) [] value = .ok t ∧
      analyze t.state target = .ok info ∧ info.ty = t.ty ∧
      (∃ i, t.state.lookup info.root = some i ∧ i.init = .avail) ∧
      info.ty.hasLinear = false ∧
      (σ' = t.state ∨ ∃ L : VarInfo → List Loan,
        σ' = t.state.update info.root (fun j => { j with loans := L j })) := by
  cases target with
  | var x => exact absurd rfl (hv x)
  | fst q | snd q | deref q =>
    all_goals
      unfold checkAssign at h
      simp only [Except.bind_eq_ok'] at h
      obtain ⟨t, ht, info, ha, h⟩ := h
      cases hl : t.state.lookup info.root with
      | none => simp [hl, throw, throwThe, MonadExceptOf.throw] at h
      | some cur =>
        simp only [hl, Except.bind_eq_ok', require_ok, requireFree_ok, requireAvail_ok] at h
        obtain ⟨_, hty, _, _, _, _, ⟨_, ⟨i, hi, hav⟩, _, hlin, hres⟩⟩ := h
        refine ⟨t, info, ht, ha, by simpa using hty, ⟨i, by rw [hl]; exact hi, hav⟩,
          by simpa using hlin, ?_⟩
        by_cases hd : info.direct = true
        · simp only [hd, ite_true, Except.bind_eq_ok', require_ok, pure_ok] at hres
          obtain ⟨_, _, hres⟩ := hres
          exact Or.inr ⟨fun j => unionLoans j.loans (loansFor info.ty t.loans), hres.symm⟩
        · have hd' : info.direct = false := by simpa using hd
          simp only [hd', Bool.false_eq_true, ite_false, pure_ok] at hres
          exact Or.inl hres.symm

end MosaicCore
