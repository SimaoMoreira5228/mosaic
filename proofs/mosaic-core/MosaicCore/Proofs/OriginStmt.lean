import MosaicCore.Proofs.Origin

namespace MosaicCore

theorem checkStmt_bounded {params : List Var} (sigs : List Sig) :
    ∀ (s : Stmt) (σ : AState) (live : List Var) (σ' : AState),
      StateBounded params σ → checkStmt sigs σ live s = .ok σ' → StateBounded params σ'
  | .skip, σ, live, σ', hσ, h => by
    simp [checkStmt, pure, Except.pure] at h
    subst h
    exact hσ
  | .seq first second, σ, live, σ', hσ, h => by
    cases h1 : checkStmt sigs σ (second.vars ++ live) first with
    | error e => simp [checkStmt, h1, bind, Except.bind] at h
    | ok σ1 =>
      simp only [checkStmt, h1, bind, Except.bind] at h
      exact checkStmt_bounded sigs second σ1 live σ'
        (checkStmt_bounded sigs first σ _ σ1 hσ h1) h
  | .letIn x init body, σ, live, σ', hσ, h => by
    unfold checkStmt at h
    simp only [bind, Except.bind] at h
    split at h
    · simp at h
    · cases ht : checkExpr sigs σ (body.vars ++ live) [] init with
      | error e => simp [ht] at h
      | ok t =>
        have hA := checkExpr_bounded sigs init σ (body.vars ++ live) [] t hσ (by simp) ht
        simp only [ht] at h
        cases hb : checkStmt sigs ((x, ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩) :: t.state) live body with
        | error e => simp [hb] at h
        | ok σ1 =>
          simp only [hb] at h
          have hentry : StateBounded params
              ((x, (⟨t.ty, Init.avail, loansFor t.ty t.loans⟩ : VarInfo)) :: t.state) := by
            intro z k hk
            rcases List.mem_cons.mp hk with he | hk
            · simp only [Prod.mk.injEq] at he
              obtain ⟨rfl, rfl⟩ := he
              exact loansFor_bounded hA.2
            · exact hA.1 z k hk
          exact exitVar_bounded (checkStmt_bounded sigs body _ live σ1 hentry hb) live [] x h
  | .assign target value, σ, live, σ', hσ, h => by
    have h' : checkAssign sigs σ live target value = .ok σ' := by simpa [checkStmt] using h
    exact checkAssign_bounded sigs σ σ' live target value hσ h'
  | .cond test t e, σ, live, σ', hσ, h => by
    unfold checkStmt at h
    simp only [bind, Except.bind] at h
    cases hi : analyze σ test with
    | error err => simp [hi] at h
    | ok info =>
      simp only [hi] at h
      repeat' split at h
      all_goals first
        | (exfalso; simp_all [throw, throwThe, MonadExceptOf.throw]; done)
        | skip
      all_goals
        exact joinStates_bounded _ _ _ (checkStmt_bounded sigs t σ live _ hσ ‹_›)
          (checkStmt_bounded sigs e σ live _ hσ ‹_›) h
  | .repeatN 0 body, σ, live, σ', hσ, h => by
    simp [checkStmt, pure, Except.pure] at h
    subst h
    exact hσ
  | .repeatN (n + 1) body, σ, live, σ', hσ, h => by
    cases h1 : checkStmt sigs σ (body.vars ++ live) body with
    | error e => simp [checkStmt, h1, bind, Except.bind] at h
    | ok σ1 =>
      simp only [checkStmt, h1, bind, Except.bind] at h
      exact checkStmt_bounded sigs (.repeatN n body) σ1 live σ'
        (checkStmt_bounded sigs body σ _ σ1 hσ h1) h
  | .consume target, σ, live, σ', hσ, h => by
    unfold checkStmt at h
    simp only [bind, Except.bind] at h
    cases target with
    | var x =>
      cases hi : analyze σ (Place.var x) with
      | error err => simp [wholeVar, hi, pure, Except.pure] at h
      | ok info =>
        simp only [wholeVar, hi, pure, Except.pure] at h
        repeat' split at h
        all_goals first
          | (exfalso; simp_all [throw, throwThe, MonadExceptOf.throw]; done)
          | (have h' := Except.ok.inj h
             subst h'
             exact update_bounded hσ x (fun i => { i with init := Init.moved, loans := [] })
               (fun i _ l hl => by cases hl))
    | fst q => simp [wholeVar, throw, throwThe, MonadExceptOf.throw] at h
    | snd q => simp [wholeVar, throw, throwThe, MonadExceptOf.throw] at h
    | deref q => simp [wholeVar, throw, throwThe, MonadExceptOf.throw] at h
  | .ret value, σ, live, σ', hσ, h => by
    simp [checkStmt, throw, throwThe, MonadExceptOf.throw] at h
termination_by s => s.weight
decreasing_by
  all_goals simp_wf
  all_goals simp [Stmt.weight, Nat.add_mul, Nat.mul_add]
  all_goals omega

end MosaicCore
