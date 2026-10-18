import MosaicCore.Proofs.OwnsRefs
import MosaicCore.Proofs.EvalOk

namespace MosaicCore

def ArgsSpecR (sigs : List Sig) (σ : AState) (es : List Expr) (tys : List Ty) (σ' : AState) :
    Prop :=
  ∀ (c : Config) (later : List Var) (envC fl : Cnt),
    EnvOK c.mem σ c.env envC → NodupKeys σ → Acct c (envC + fl) → NoRefs c →
    ∃ (vs : List Val) (m : Mem) (n : Nat) (ds : List Val) (envC' nv nc : Cnt),
      evalArgs sigs c later [] es = some (vs, m, n, ds) ∧ EnvOK m σ' c.env envC' ∧
        OwnsTysR m tys vs nv ∧ OwnsList m ds nc ∧
        Acct (c.withMN m n) (envC' + fl + nv + nc) ∧ ∀ b, 0 < fl b → m b = c.mem b

theorem args_consR (sigs : List Sig) (σ : AState) (e : Expr) (es : List Expr) (t : Ty)
    (ts : List Ty) (a : Typed) (σ2 : AState) (hspec : EvalSpec sigs σ e a) (hty : a.ty = t)
    (hrest : ArgsSpecR sigs a.state es ts σ2) : ArgsSpecR sigs σ (e :: es) (t :: ts) σ2 := by
  intro c later envC fl hE hN hA hR
  obtain ⟨p0, envC0, nv0, nc0, hev0, hE0, hown0, hcons0, hA0, hfr0⟩ :=
    hspec c (later ++ Expr.listVars es) envC fl hE hN hA hR
  have hN0 := nodup_of_env hE hE0 hN
  let c1 := c.withMN p0.mem p0.next
  have hR1 : NoRefs c1 := NoRefs.of_env (c := c1) hE0 hR.2
  have hA1 : Acct c1 (envC0 + (fl + nv0 + nc0)) :=
    hA0.congr (Cnt.ext fun y => by simp <;> omega)
  obtain ⟨vs, m, n, ds, envC1, nv1, nc1, hev1, hE1, hown1, hcons1, hA2, hfr1⟩ :=
    hrest c1 later envC0 (fl + nv0 + nc0) hE0 hN0 hA1 hR1
  have hmem : ∀ b, 0 < (nv0 + nc0) b → m b = p0.mem b := fun b hb =>
    hfr1 b (by simp at hb ⊢; omega)
  refine ⟨p0.value :: vs, m, n, p0.consumed ++ ds, envC1, nv0 + nv1, nc0 + nc1, ?_, hE1, ?_, ?_,
    ?_, ?_⟩
  · have h1 : evalArgs sigs
        { mem := p0.mem, next := p0.next, env := c.env, ks := c.ks, result := c.result, defers := c.defers }
        later [] es = some (vs, m, n, ds) := hev1
    simp [evalArgs, hev0, Owns.refs hown0, h1]
  · refine Or.inl ⟨nv0, nv1, ?_, hown1, rfl⟩
    rw [← hty]
    exact Owns.frame hown0 (fun b hb => hmem b (by simp; omega))
  · exact OwnsList.append (OwnsList.frame hcons0 (fun b hb => hmem b (by simp; omega))) hcons1
  · refine Acct.congr hA2 ?_
    exact Cnt.ext fun y => by simp <;> omega
  · intro b hb
    rw [hfr1 b (by simp; omega)]
    exact hfr0 b hb

theorem eval_callR (sigs : List Sig) (σ : AState) (callee : Nat) (args : List Expr) (sig : Sig)
    (σ' : AState) (tr : Typed) (hsig : sigs[callee]? = some sig) (hres : sig.resultTy = some tr.ty)
    (hlen : args.length = sig.params.length) (hnv : sig.ret ≠ RetKind.view)
    (hargs : ArgsSpecR sigs σ args sig.params σ') (hst : tr.state = σ') :
    EvalSpec sigs σ (.call callee args) tr := by
  intro c later envC fl hE hN hA hR
  obtain ⟨vs, m, n, ds, envC', nv, nc, hev, hE', hOT, hOL, hA', hfr⟩ :=
    hargs c later envC fl hE hN hA hR
  have hcall : evalExpr sigs c later [] (.call callee args) =
      (callResult sig vs m n).bind (fun p => some { p with consumed := ds ++ p.consumed }) := by
    simp [evalExpr, hsig, ensure, hlen, hev]
  have hvs : OwnsList m vs nv := hOT.toList
  have hn0 : (envC' + fl + nv + nc) n = 0 := by
    have := hA'.free_next
    simpa using this
  cases hret : sig.ret with
  | unit =>
    have hty : tr.ty = .unit := by
      unfold Sig.resultTy at hres
      simp [hret] at hres
      exact hres.symm
    refine ⟨⟨.unit, m, n, ds ++ vs⟩, envC', 0, nc + nv, ?_, ?_, ?_, ?_, ?_, ?_⟩
    · rw [hcall]; simp [callResult, hret]
    · rw [hst]; exact hE'
    · rw [hty]; exact Owns.unit
    · exact OwnsList.append hOL hvs
    · exact hA'.congr (Cnt.ext fun y => by simp <;> omega)
    · exact hfr
  | fresh =>
    have hty : tr.ty = .box .int := by
      unfold Sig.resultTy at hres
      simp [hret] at hres
      exact hres.symm
    have hfresh : ∀ b, 0 < (envC' + fl + nv + nc) b → (m.set n (some (.int 0))) b = m b :=
      fun b hb => by
        have : b ≠ n := fun e => by subst e; omega
        simp [this]
    refine ⟨⟨.box n, m.set n (some (.int 0)), n + 1, ds ++ vs⟩, envC', Cnt.one n + 0, nc + nv,
      ?_, ?_, ?_, ?_, ?_, ?_⟩
    · rw [hcall]; simp [callResult, hret]
    · rw [hst]; exact hE'.frame (fun b hb => hfresh b (by simp; omega))
    · rw [hty]
      exact Owns.box n .int (.int 0) 0 _ (by simp) (Owns.int 0) rfl
    · exact OwnsList.append (OwnsList.frame hOL (fun b hb => hfresh b (by simp; omega)))
        (OwnsList.frame hvs (fun b hb => hfresh b (by simp; omega)))
    · have := hA'.alloc (c' := c.withMN (m.set n (some (.int 0))) (n + 1)) (v := .int 0) rfl rfl
      refine Acct.congr this ?_
      exact Cnt.ext fun y => by simp <;> omega
    · intro b hb
      show (m.set n (some (.int 0))) b = c.mem b
      rw [hfresh b (by have := hfr b hb; simp; omega)]
      exact hfr b hb
  | view => exact absurd hret hnv

end MosaicCore
