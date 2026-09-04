import MosaicCore.Proofs.OriginStmt

namespace MosaicCore

theorem bindParam_bounded {params : List Var} (σ σ' : AState) (param : Var × Ty)
    (hσ : StateBounded params σ) (hp : param.1 ∈ params)
    (h : bindParam σ param = .ok σ') : StateBounded params σ' := by
  unfold bindParam at h
  simp only [bind, Except.bind] at h
  repeat' split at h
  all_goals first
    | (exfalso; simp_all [throw, throwThe, MonadExceptOf.throw]; done)
    | (have h' := Except.ok.inj h
       subst h'
       intro z k hk
       rcases List.mem_cons.mp hk with he | hk
       · simp only [Prod.mk.injEq] at he
         obtain ⟨rfl, rfl⟩ := he
         intro l hl y hy
         simp [paramEntry] at hl
         obtain ⟨m, _, rfl⟩ := hl
         simp at hy
         subst hy
         exact hp
       · exact hσ z k hk)

theorem bindParams_bounded {params : List Var} :
    ∀ (ps : List (Var × Ty)) (acc σ : AState), (∀ p ∈ ps, p.1 ∈ params) →
      StateBounded params acc → ps.foldlM bindParam acc = .ok σ → StateBounded params σ
  | [], acc, σ, _, hacc, h => by
    simp [pure, Except.pure] at h
    subst h
    exact hacc
  | p :: ps, acc, σ, hps, hacc, h => by
    simp only [List.foldlM, bind, Except.bind] at h
    cases hb : bindParam acc p with
    | error e => simp [hb] at h
    | ok acc' =>
      simp only [hb] at h
      exact bindParams_bounded ps acc' σ (fun q hq => hps q (List.mem_cons_of_mem _ hq))
        (bindParam_bounded acc acc' p hacc (hps p (List.mem_cons_self ..)) hb) h

theorem bindLocals_bounded {params : List Var} (sigs : List Sig) (later : List Var) :
    ∀ (ls : List (Var × Expr)) (σ σ' : AState), StateBounded params σ →
      bindLocals sigs later ls σ = .ok σ' → StateBounded params σ'
  | [], σ, σ', hσ, h => by
    simp [bindLocals, pure, Except.pure] at h
    subst h
    exact hσ
  | (x, e) :: rest, σ, σ', hσ, h => by
    unfold bindLocals at h
    simp only [bind, Except.bind] at h
    split at h
    · simp at h
    · cases ht : checkExpr sigs σ ((rest.flatMap fun (_, e') => e'.vars) ++ later) [] e with
      | error err => simp [ht] at h
      | ok t =>
        have hA := checkExpr_bounded sigs e σ _ [] t hσ (by simp) ht
        simp only [ht] at h
        refine bindLocals_bounded sigs later rest _ σ' ?_ h
        intro z k hk
        rcases List.mem_cons.mp hk with he | hk
        · simp only [Prod.mk.injEq] at he
          obtain ⟨rfl, rfl⟩ := he
          exact loansFor_bounded hA.2
        · exact hA.1 z k hk

theorem returned_view_origin (sigs : List Sig) (f : Func) (h : checkFunc sigs f = .ok ()) :
    ∃ σ r, checkExpr sigs σ [] [] f.result = .ok r ∧
      ∀ l ∈ r.loans, ∃ x, l.loc.root = Root.ext x ∧ x ∈ f.params.map Prod.fst := by
  unfold checkFunc at h
  simp only [bind, Except.bind] at h
  cases h0 : bindCheckParams f.params with
  | error e => simp [h0] at h
  | ok σ0 =>
    simp only [h0] at h
    cases h1 : bindLocals sigs (f.body.vars ++ f.result.vars) f.locals σ0 with
    | error e => simp [h1] at h
    | ok σ1 =>
      simp only [h1] at h
      cases h2 : checkStmt sigs σ1 f.result.vars f.body with
      | error e => simp [h2] at h
      | ok σ2 =>
        simp only [h2] at h
        cases h3 : checkExpr sigs σ2 [] [] f.result with
        | error e => simp [h3] at h
        | ok r =>
          simp only [h3, require, pure, Except.pure] at h
          have hb0 : StateBounded (f.params.map Prod.fst) σ0 :=
            bindParams_bounded f.params [] σ0 (fun p hp => List.mem_map_of_mem hp)
              (fun x i hi => by simp at hi) h0
          have hb1 := bindLocals_bounded sigs _ f.locals σ0 σ1 hb0 h1
          have hb2 := checkStmt_bounded sigs f.body σ1 _ σ2 hb1 h2
          have hr := checkExpr_bounded sigs f.result σ2 [] [] r hb2 (by simp) h3
          refine ⟨σ2, r, h3, ?_⟩
          intro l hl
          by_cases hext : r.loans.all Loan.isExternal = true
          · have hl' := List.all_eq_true.mp hext l hl
            cases hroot : l.loc.root with
            | frame x => simp [Loan.isExternal, hroot] at hl'
            | ext x => exact ⟨x, rfl, hr.2 l hl x hroot⟩
          · simp [hext, throw, throwThe, MonadExceptOf.throw] at h

end MosaicCore
