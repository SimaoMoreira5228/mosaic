import MosaicCore.Proofs.EvalTail

namespace MosaicCore

theorem call_frag_inv (sigs : List Sig) (callee : Nat) (args : List Expr) (sig : Sig)
    (hsig : sigs[callee]? = some sig) (h : (Expr.call callee args).fragOK sigs = true)
    (hnb : ¬ Expr.listNoBorrow args = true) :
    sig.ret ≠ RetKind.view ∧ Expr.argsFrag sigs args = true := by
  simp only [Expr.fragOK, hsig, Option.map_some, Option.getD_some, Bool.or_eq_true,
    Bool.and_eq_true, bne_iff_ne, ne_eq] at h
  rcases h with h | ⟨h1, h2⟩
  · exact absurd h hnb
  · exact ⟨h1, h2⟩

mutual

theorem eval_okF (sigs : List Sig) :
    ∀ (e : Expr) (σ : AState) (live : List Var) (held : List Loan) (tr : Typed),
      checkExpr sigs σ live held e = .ok tr → e.fragOK sigs = true → EvalSpec sigs σ e tr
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
  | .borrow _ _, σ, live, held, tr, h, hb => by simp [Expr.fragOK] at hb
  | .alloc inner, σ, live, held, tr, h, hb => by
    obtain ⟨t, ht, hty, hst⟩ := alloc_inv sigs σ live held inner tr h
    exact eval_alloc sigs σ inner t tr (eval_okF sigs inner σ live held t ht hb) hty hst
  | .pair left right, σ, live, held, tr, h, hb => by
    obtain ⟨a, b, ha, hb', hty, hst⟩ := pair_inv sigs σ live held left right tr h
    simp only [Expr.fragOK, Bool.and_eq_true] at hb
    exact eval_pair sigs σ left right a b tr
      (eval_okF sigs left σ _ held a ha hb.1) (eval_okF sigs right a.state live _ b hb' hb.2)
      hty hst
  | .variant left right tag payload, σ, live, held, tr, h, hb => by
    obtain ⟨t, ht, _, _, hty, _, htr, hst, _⟩ :=
      variant_inv sigs σ live held left right tag payload tr h
    simp only [Expr.fragOK] at hb
    exact eval_variant sigs σ live held left right tag payload t tr
      (eval_okF sigs payload σ live held t ht hb) hty htr hst
  | .call callee args, σ, live, held, tr, h, hb => by
    obtain ⟨sig, lists, σ', hsig, hres, hlen, hc, hst⟩ := call_inv sigs σ live held callee args tr h
    by_cases hnb : Expr.listNoBorrow args = true
    · exact eval_call sigs σ callee args sig σ' tr hsig hres hlen
        (args_ok sigs args sig.params σ live held lists σ' hc hnb) hst
    · obtain ⟨hnv, hargs⟩ := call_frag_inv sigs callee args sig hsig hb hnb
      exact eval_callR sigs σ callee args sig σ' tr hsig hres hlen hnv
        (args_okF sigs args sig.params σ live held lists σ' hc hargs) hst

theorem args_okF (sigs : List Sig) :
    ∀ (es : List Expr) (tys : List Ty) (σ : AState) (live : List Var) (held : List Loan)
      (lists : List (List Loan)) (σ' : AState),
      checkArgs sigs σ live held es tys = .ok (lists, σ') → Expr.argsFrag sigs es = true →
      ArgsSpecR sigs σ es tys σ'
  | [], tys, σ, live, held, lists, σ', h, hb => by
    rcases args_inv sigs σ live held [] tys lists σ' h with
      ⟨_, rfl, hσ⟩ | ⟨e, es', t, ts', a, lists', σ2, hes, _⟩
    · rw [hσ]
      intro c later envC fl hE hN hA hR
      refine ⟨[], c.mem, c.next, [], envC, 0, 0, by simp [evalArgs], hE, rfl, rfl, ?_,
        fun b _ => rfl⟩
      simp
      exact hA.congr (Cnt.ext fun a => by simp)
    · simp at hes
  | e :: es', tys, σ, live, held, lists, σ', h, hb => by
    by_cases hfl : e.flatBorrow = true
    · have hb' : Expr.allTail es' = true := by
        simpa [Expr.argsFrag, hfl] using hb
      have hall : Expr.allTail (e :: es') = true := by
        simp only [Expr.allTail, List.all_cons, Bool.and_eq_true, Expr.tailItem, hfl,
          Bool.true_or, true_and]
        exact hb'
      intro c later envC fl hE hN hA hR
      exact args_tailH sigs (e :: es') σ live held tys lists σ' h hall c later envC fl []
        hE hN hA hR (Cover.nil c held)
    · rcases args_inv sigs σ live held (e :: es') tys lists σ' h with
        ⟨hes, _⟩ | ⟨e0, es0, t, ts, a, lists', σ2, hes, hts, ha, hty, hr, hσ⟩
      · simp at hes
      · obtain ⟨rfl, rfl⟩ := List.cons.inj hes
        subst hts hσ
        have hfl' : e.flatBorrow = false := by simpa using hfl
        simp only [Expr.argsFrag, hfl', Bool.false_eq_true, ite_false, Bool.and_eq_true] at hb
        exact args_consR sigs σ e es' t ts a σ' (eval_okF sigs e σ _ held a ha hb.1) hty
          (args_okF sigs es' ts a.state live _ lists' σ' hr hb.2)

end

end MosaicCore
