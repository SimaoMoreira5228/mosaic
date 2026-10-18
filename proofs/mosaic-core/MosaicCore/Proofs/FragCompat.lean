import MosaicCore.Proofs.StmtBasic

namespace MosaicCore

theorem Stmt.fragOK_of_noBorrow (sigs : List Sig) :
    ∀ s : Stmt, s.noBorrow = true → s.fragOK sigs = true
  | .skip, _ => rfl
  | .seq a b, h => by
    simp only [Stmt.noBorrow, Bool.and_eq_true] at h
    simp [Stmt.fragOK, Stmt.fragOK_of_noBorrow sigs a h.1, Stmt.fragOK_of_noBorrow sigs b h.2]
  | .letIn x init body, h => by
    simp only [Stmt.noBorrow, Bool.and_eq_true] at h
    simp [Stmt.fragOK, Expr.fragOK_of_noBorrow sigs init h.1,
      Stmt.fragOK_of_noBorrow sigs body h.2]
  | .assign _ value, h => by
    simp only [Stmt.noBorrow] at h
    simp [Stmt.fragOK, Expr.fragOK_of_noBorrow sigs value h]
  | .cond _ t e, h => by
    simp only [Stmt.noBorrow, Bool.and_eq_true] at h
    simp [Stmt.fragOK, Stmt.fragOK_of_noBorrow sigs t h.1, Stmt.fragOK_of_noBorrow sigs e h.2]
  | .matchEnum _ _ t _ e, h => by
    simp only [Stmt.noBorrow, Bool.and_eq_true] at h
    simp [Stmt.fragOK, Stmt.fragOK_of_noBorrow sigs t h.1, Stmt.fragOK_of_noBorrow sigs e h.2]
  | .repeatN _ body, h => by
    simp only [Stmt.noBorrow] at h
    simp [Stmt.fragOK, Stmt.fragOK_of_noBorrow sigs body h]
  | .tryEnum _ _ _, h => by simp [Stmt.noBorrow] at h
  | .whileLoop _ _, h => by simp [Stmt.noBorrow] at h
  | .deferIn _ _, h => by simp [Stmt.noBorrow] at h
  | .errDeferIn _ _, h => by simp [Stmt.noBorrow] at h
  | .consume _, _ => rfl
  | .ret value, h => by
    simp only [Stmt.noBorrow] at h
    simp [Stmt.fragOK, Expr.fragOK_of_noBorrow sigs value h]

end MosaicCore
