import MosaicCore.Proofs.EvalBasic

namespace MosaicCore

def Place.flat : Place → Bool
  | .var _ => true
  | .fst inner => inner.flat
  | .snd inner => inner.flat
  | .deref _ => false

def Expr.flatBorrow : Expr → Bool
  | .borrow _ p => p.flat
  | _ => false

def Expr.allFlatBorrows (es : List Expr) : Bool := es.all Expr.flatBorrow

mutual

def Expr.fragOK (sigs : List Sig) : Expr → Bool
  | .borrow _ _ => false
  | .alloc inner => inner.fragOK sigs
  | .pair left right => left.fragOK sigs && right.fragOK sigs
  | .call callee args =>
    Expr.listNoBorrow args ||
      ((sigs[callee]?.map fun sig => sig.ret != RetKind.view).getD false &&
        Expr.argsFrag sigs args)
  | _ => true

def Expr.argsFrag (sigs : List Sig) : List Expr → Bool
  | [] => true
  | e :: rest =>
    if e.flatBorrow then Expr.allFlatBorrows rest else e.fragOK sigs && Expr.argsFrag sigs rest

end

def Stmt.fragOK (sigs : List Sig) : Stmt → Bool
  | .skip => true
  | .seq first second => first.fragOK sigs && second.fragOK sigs
  | .letIn _ init body => init.fragOK sigs && body.fragOK sigs
  | .assign _ value => value.fragOK sigs
  | .cond _ t e => t.fragOK sigs && e.fragOK sigs
  | .repeatN _ body => body.fragOK sigs
  | .consume _ => true
  | .ret value => value.fragOK sigs

def ArgBorrowFree (sigs : List Sig) (f : Func) : Prop :=
  (∀ p ∈ f.params, ¬ p.2.hasBorrow = true) ∧ (∀ p ∈ f.locals, p.2.fragOK sigs = true) ∧
    f.body.fragOK sigs = true ∧ f.result.fragOK sigs = true

mutual

theorem Expr.fragOK_of_noBorrow (sigs : List Sig) :
    ∀ e : Expr, e.noBorrow = true → e.fragOK sigs = true
  | .unit, _ => rfl
  | .int _, _ => rfl
  | .copy _, _ => rfl
  | .move _, _ => rfl
  | .borrow _ _, h => by simp [Expr.noBorrow] at h
  | .alloc inner, h => Expr.fragOK_of_noBorrow sigs inner h
  | .openResource, _ => rfl
  | .pair l r, h => by
    simp only [Expr.noBorrow, Bool.and_eq_true] at h
    simp [Expr.fragOK, Expr.fragOK_of_noBorrow sigs l h.1, Expr.fragOK_of_noBorrow sigs r h.2]
  | .call callee args, h => by
    simp [Expr.fragOK, h, Expr.noBorrow] at h ⊢
    exact Or.inl h

end

end MosaicCore
