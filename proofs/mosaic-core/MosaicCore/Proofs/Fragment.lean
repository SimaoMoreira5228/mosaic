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

def Expr.leaf : Expr → Bool
  | .unit => true
  | .int _ => true
  | .openResource => true
  | .copy p => p.flat
  | .move (.var _) => true
  | _ => false

def Expr.tailItem (e : Expr) : Bool := e.flatBorrow || e.leaf

def Expr.allTail (es : List Expr) : Bool := es.all Expr.tailItem

mutual

def Expr.fragOK (sigs : List Sig) : Expr → Bool
  | .borrow _ _ => false
  | .alloc inner => inner.fragOK sigs
  | .pair left right => left.fragOK sigs && right.fragOK sigs
  | .variant _ _ _ payload => payload.fragOK sigs
  | .call callee args =>
    Expr.listNoBorrow args ||
      ((sigs[callee]?.map fun sig => sig.ret != RetKind.view).getD false &&
        Expr.argsFrag sigs args)
  | _ => true

def Expr.argsFrag (sigs : List Sig) : List Expr → Bool
  | [] => true
  | e :: rest =>
    if e.flatBorrow then Expr.allTail rest else e.fragOK sigs && Expr.argsFrag sigs rest

end

def Stmt.fragOK (sigs : List Sig) : Stmt → Bool
  | .skip => true
  | .seq first second => first.fragOK sigs && second.fragOK sigs
  | .letIn _ init body => init.fragOK sigs && body.fragOK sigs
  | .assign _ value => value.fragOK sigs
  | .cond _ t e => t.fragOK sigs && e.fragOK sigs
  | .matchEnum _ _ t _ e => t.fragOK sigs && e.fragOK sigs
  | .tryEnum _ _ _ => false
  | .whileLoop _ _ => false
  | .deferIn _ _ => false
  | .errDeferIn _ _ => false
  | .repeatN _ body => body.fragOK sigs
  | .consume _ => true
  | .ret value => value.fragOK sigs

def ArgBorrowFree (sigs : List Sig) (f : Func) : Prop :=
  (∀ p ∈ f.params, ¬ p.2.hasBorrow = true) ∧ (∀ p ∈ f.locals, p.2.fragOK sigs = true) ∧
    f.body.fragOK sigs = true ∧ f.result.fragOK sigs = true

theorem Expr.fragOK_of_leaf (sigs : List Sig) :
    ∀ e : Expr, e.leaf = true → e.fragOK sigs = true
  | .unit, _ => rfl
  | .int _, _ => rfl
  | .openResource, _ => rfl
  | .copy _, _ => rfl
  | .move _, _ => rfl
  | .borrow _ _, h => by simp [Expr.leaf] at h
  | .alloc _, h => by simp [Expr.leaf] at h
  | .pair _ _, h => by simp [Expr.leaf] at h
  | .variant _ _ _ _, h => by simp [Expr.leaf] at h
  | .call _ _, h => by simp [Expr.leaf] at h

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
  | .variant _ _ _ payload, h => by
    simp only [Expr.noBorrow] at h
    exact Expr.fragOK_of_noBorrow sigs payload h
  | .call callee args, h => by
    simp [Expr.fragOK, h, Expr.noBorrow] at h ⊢
    exact Or.inl h

end

end MosaicCore
