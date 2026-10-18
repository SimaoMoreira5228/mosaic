import MosaicCore.Proofs.StmtLet
import MosaicCore.Proofs.MatchRun

namespace MosaicCore

theorem run_stmt (sigs : List Sig) :
    ∀ (s : Stmt) (σ : AState) (live : List Var) (σ' : AState),
      checkStmt sigs σ live s = .ok σ' → s.fragOK sigs = true → RunSpec sigs σ σ' s
  | .skip, σ, live, σ', h, _ => by
    have : σ' = σ := by
      unfold checkStmt at h
      exact (pure_ok.mp h.symm)
    subst this
    exact run_skip sigs σ'
  | .seq a b, σ, live, σ', h, hb => by
    obtain ⟨σ1, h1, h2⟩ := seq_inv h
    simp only [Stmt.fragOK, Bool.and_eq_true] at hb
    exact run_seq sigs σ σ1 σ' a b (run_stmt sigs a σ _ σ1 h1 hb.1) (run_stmt sigs b σ1 live σ' h2 hb.2)
  | .letIn x init body, σ, live, σ', h, hb => by
    simp only [Stmt.fragOK, Bool.and_eq_true] at hb
    exact run_letIn sigs σ σ' live x init body hb.1
      (fun σb σ1 hc => run_stmt sigs body σb live σ1 hc hb.2) h
  | .assign target value, σ, live, σ', h, hb => by
    simp only [Stmt.fragOK] at hb
    have h' : checkAssign sigs σ live target value = .ok σ' := by
      unfold checkStmt at h
      exact h
    cases target with
    | var x => exact run_assign_var sigs σ σ' live x value hb h'
    | fst q => exact run_assign_place sigs σ σ' live _ value hb (fun x => by simp) h'
    | snd q => exact run_assign_place sigs σ σ' live _ value hb (fun x => by simp) h'
    | deref q => exact run_assign_place sigs σ σ' live _ value hb (fun x => by simp) h'
  | .cond test t e, σ, live, σ', h, hb => by
    simp only [Stmt.fragOK, Bool.and_eq_true] at hb
    exact run_cond sigs σ σ' live test t e h
      (fun a hc => run_stmt sigs t σ live a hc hb.1) (fun b hc => run_stmt sigs e σ live b hc hb.2)
  | .matchEnum x y lt z rt, σ, live, σ', h, hb => by
    simp only [Stmt.fragOK, Bool.and_eq_true] at hb
    obtain ⟨i, lty, rty, σL, a, σR, b, hxi, hity, hinit, _, _, hcp, hy, hz, _, hL, hA, hR, hB, hj⟩ :=
      matchEnum_inv h
    exact run_match_spec sigs σ σ' live x y z lt rt i lty rty σL σR a b hxi hity hinit
      hcp hy hz hA hB hj
      (run_stmt sigs lt _ live σL hL hb.1) (run_stmt sigs rt _ live σR hR hb.2)
  | .tryEnum _ _ _, _, _, _, _, hb => by simp [Stmt.fragOK] at hb
  | .whileLoop _ _, _, _, _, _, hb => by simp [Stmt.fragOK] at hb
  | .deferIn _ _, _, _, _, _, hb => by simp [Stmt.fragOK] at hb
  | .errDeferIn _ _, _, _, _, _, hb => by simp [Stmt.fragOK] at hb
  | .repeatN n body, σ, live, σ', h, hb => by
    simp only [Stmt.fragOK] at hb
    exact run_repeat sigs live body (fun σ1 σ2 hc => run_stmt sigs body σ1 _ σ2 hc hb) n σ σ' h
  | .consume target, σ, live, σ', h, _ => run_consume sigs σ σ' live target h
  | .ret _, σ, live, σ', h, _ => by
    unfold checkStmt at h
    simp [throw, throwThe, MonadExceptOf.throw] at h

end MosaicCore
