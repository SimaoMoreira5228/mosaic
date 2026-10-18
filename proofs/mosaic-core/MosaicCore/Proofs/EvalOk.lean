import MosaicCore.Proofs.EvalCompound

namespace MosaicCore

mutual

theorem eval_ok (sigs : List Sig) :
    ∀ (e : Expr) (σ : AState) (live : List Var) (held : List Loan) (tr : Typed),
      checkExpr sigs σ live held e = .ok tr → e.noBorrow = true → EvalSpec sigs σ e tr
  | .unit, σ, live, held, tr, h, _ => by
    simp only [checkExpr, pure_ok] at h
    subst h
    exact eval_unit sigs σ _ rfl rfl
  | .int k, σ, live, held, tr, h, _ => by
    simp only [checkExpr, pure_ok] at h
    subst h
    exact eval_int sigs σ k _ rfl rfl
  | .openResource, σ, live, held, tr, h, _ => by
    simp only [checkExpr, pure_ok] at h
    subst h
    exact eval_open sigs σ _ rfl rfl
  | .copy p, σ, live, held, tr, h, _ => eval_copy sigs σ live held p tr h
  | .move p, σ, live, held, tr, h, _ => eval_move sigs σ live held p tr h
  | .borrow _ _, σ, live, held, tr, h, hb => by simp [Expr.noBorrow] at hb
  | .alloc inner, σ, live, held, tr, h, hb => by
    obtain ⟨t, ht, hty, hst⟩ := alloc_inv sigs σ live held inner tr h
    exact eval_alloc sigs σ inner t tr (eval_ok sigs inner σ live held t ht hb) hty hst
  | .pair left right, σ, live, held, tr, h, hb => by
    obtain ⟨a, b, ha, hb', hty, hst⟩ := pair_inv sigs σ live held left right tr h
    simp only [Expr.noBorrow, Bool.and_eq_true] at hb
    exact eval_pair sigs σ left right a b tr
      (eval_ok sigs left σ _ held a ha hb.1) (eval_ok sigs right a.state live _ b hb' hb.2) hty hst
  | .variant left right tag payload, σ, live, held, tr, h, hb => by
    obtain ⟨t, ht, _, _, hty, _, htr, hst, _⟩ :=
      variant_inv sigs σ live held left right tag payload tr h
    simp only [Expr.noBorrow] at hb
    exact eval_variant sigs σ live held left right tag payload t tr
      (eval_ok sigs payload σ live held t ht hb) hty htr hst
  | .call callee args, σ, live, held, tr, h, hb => by
    obtain ⟨sig, lists, σ', hsig, hres, hlen, hc, hst⟩ := call_inv sigs σ live held callee args tr h
    simp only [Expr.noBorrow] at hb
    exact eval_call sigs σ callee args sig σ' tr hsig hres hlen
      (args_ok sigs args sig.params σ live held lists σ' hc hb) hst

theorem args_ok (sigs : List Sig) :
    ∀ (es : List Expr) (tys : List Ty) (σ : AState) (live : List Var) (held : List Loan)
      (lists : List (List Loan)) (σ' : AState),
      checkArgs sigs σ live held es tys = .ok (lists, σ') → Expr.listNoBorrow es = true →
      ArgsSpec sigs σ es tys σ'
  | [], tys, σ, live, held, lists, σ', h, hb => by
    rcases args_inv sigs σ live held [] tys lists σ' h with
      ⟨_, rfl, hσ⟩ | ⟨e, es', t, ts', a, lists', σ2, hes, _⟩
    · rw [hσ]
      exact args_nil sigs σ
    · simp at hes
  | e :: es', tys, σ, live, held, lists, σ', h, hb => by
    rcases args_inv sigs σ live held (e :: es') tys lists σ' h with
      ⟨hes, _⟩ | ⟨e0, es0, t, ts, a, lists', σ2, hes, hts, ha, hty, hr, hσ⟩
    · simp at hes
    · obtain ⟨rfl, rfl⟩ := List.cons.inj hes
      subst hts hσ
      simp only [Expr.listNoBorrow, Bool.and_eq_true] at hb
      exact args_cons sigs σ e es' t ts a σ' (eval_ok sigs e σ _ held a ha hb.1) hty
        (args_ok sigs es' ts a.state live _ lists' σ' hr hb.2)

end

end MosaicCore
