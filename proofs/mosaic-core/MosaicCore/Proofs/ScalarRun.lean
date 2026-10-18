import MosaicCore.Proofs.ScalarLet
import MosaicCore.Proofs.ScalarWrite

namespace MosaicCore

theorem run_stmt_s (sigs : List Sig) :
    ∀ (s : Stmt) (σ : AState) (live : List Var) (σ' : AState), s.scalar = true →
      checkStmt sigs σ live s = .ok σ' → SRun sigs σ σ' live s
  | .skip, σ, live, σ', _, h => by
    have : σ' = σ := by
      unfold checkStmt at h
      exact (pure_ok.mp h.symm)
    subst this
    exact run_skip_s sigs σ' live
  | .seq a b, σ, live, σ', hs, h => by
    obtain ⟨σ1, h1, h2⟩ := seq_inv h
    simp only [Stmt.scalar, Bool.and_eq_true] at hs
    exact run_seq_s sigs σ σ1 σ' live a b (run_stmt_s sigs a σ _ σ1 hs.1 h1)
      (run_stmt_s sigs b σ1 live σ' hs.2 h2)
  | .letIn x init body, σ, live, σ', hs, h => by
    simp only [Stmt.scalar, Bool.and_eq_true] at hs
    exact run_let_s sigs σ σ' live x init body hs.1
      (fun σb σ1 hc => run_stmt_s sigs body σb live σ1 hs.2 hc) h
  | .assign (.var x) value, σ, live, σ', hs, h => by
    have h' : checkAssign sigs σ live (.var x) value = .ok σ' := by
      unfold checkStmt at h
      exact h
    exact run_assign_s sigs σ σ' live x value (by simpa [Stmt.scalar] using hs) h'
  | .cond (.var x) t e, σ, live, σ', hs, h => by
    simp only [Stmt.scalar, Bool.and_eq_true] at hs
    exact run_cond_s sigs σ σ' live x t e hs.1 hs.2
      (fun a hc => run_stmt_s sigs t σ live a hs.1 hc)
      (fun b hc => run_stmt_s sigs e σ live b hs.2 hc) h
  | .repeatN n body, σ, live, σ', hs, h => by
    simp only [Stmt.scalar] at hs
    exact run_repeat_s sigs live body
      (fun σ1 σ2 hc => run_stmt_s sigs body σ1 _ σ2 hs hc) n σ σ' h
  | .assign (.fst _) _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .assign (.snd _) _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .assign (.deref (.var x)) value, σ, live, σ', hs, h => by
    have h' : checkAssign sigs σ live (.deref (.var x)) value = .ok σ' := by
      unfold checkStmt at h
      exact h
    exact run_assign_deref_s sigs σ σ' live x value (by simpa [Stmt.scalar] using hs) h'
  | .assign (.deref (.fst _)) _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .assign (.deref (.snd _)) _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .assign (.deref (.deref _)) _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .cond (.fst _) _ _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .cond (.snd _) _ _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .cond (.deref _) _ _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .tryEnum _ _ _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .whileLoop _ _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .deferIn _ _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .errDeferIn _ _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .consume _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs
  | .ret _, _, _, _, hs, _ => by simp [Stmt.scalar] at hs

end MosaicCore
