import MosaicCore.Proofs.EvalPlace
import MosaicCore.Proofs.OwnsTys

namespace MosaicCore

theorem eval_alloc (sigs : List Sig) (σ : AState) (inner : Expr) (t tr : Typed)
    (hspec : EvalSpec sigs σ inner t) (hty : tr.ty = .box t.ty) (hst : tr.state = t.state) :
    EvalSpec sigs σ (.alloc inner) tr := by
  intro c later envC fl hE hN hA hR
  obtain ⟨p0, envC0, nv0, nc0, hev, hE0, hown0, hcons0, hA0, hfr0⟩ :=
    hspec c later envC fl hE hN hA hR
  have h0 := hA0.free_next
  simp only [Config.withMN_next, Cnt.add_apply] at h0
  have hfresh : ∀ b, 0 < (envC0 + fl + nv0 + nc0) b → (p0.mem.set p0.next (some p0.value)) b =
      p0.mem b := fun b hb => by
    have : b ≠ p0.next := fun e => by subst e; simp at hb; omega
    simp [this]
  refine ⟨⟨.box p0.next, p0.mem.set p0.next (some p0.value), p0.next + 1, p0.consumed⟩, envC0,
    Cnt.one p0.next + nv0, nc0, by simp [evalExpr, hev], ?_, ?_, ?_, ?_, ?_⟩
  · rw [hst]
    exact hE0.frame (fun b hb => hfresh b (by simp; omega))
  · rw [hty]
    exact Owns.box p0.next t.ty p0.value nv0 _ (by simp)
      (Owns.frame hown0 (fun b hb => hfresh b (by simp; omega))) rfl
  · exact OwnsList.frame hcons0 (fun b hb => hfresh b (by simp; omega))
  · have := hA0.alloc (c' := c.withMN (p0.mem.set p0.next (some p0.value)) (p0.next + 1))
      (v := p0.value) rfl rfl
    refine Acct.congr this ?_
    exact Cnt.ext fun y => by simp <;> omega
  · intro b hb
    show (p0.mem.set p0.next (some p0.value)) b = c.mem b
    rw [hfresh b (by have := hfr0; simp; omega)]
    exact hfr0 b hb

theorem eval_pair (sigs : List Sig) (σ : AState) (left right : Expr) (a b tr : Typed)
    (hl : EvalSpec sigs σ left a) (hr : EvalSpec sigs a.state right b)
    (hty : tr.ty = .pair a.ty b.ty) (hst : tr.state = b.state) :
    EvalSpec sigs σ (.pair left right) tr := by
  intro c later envC fl hE hN hA hR
  obtain ⟨p0, envC0, nv0, nc0, hev0, hE0, hown0, hcons0, hA0, hfr0⟩ :=
    hl c (later ++ right.vars) envC fl hE hN hA hR
  have hN0 := nodup_of_env hE hE0 hN
  let c1 := c.withMN p0.mem p0.next
  have hR1 : NoRefs c1 := NoRefs.of_env (c := c1) hE0 hR.2
  have hA1 : Acct c1 (envC0 + (fl + nv0 + nc0)) :=
    hA0.congr (Cnt.ext fun y => by simp <;> omega)
  obtain ⟨p1, envC1, nv1, nc1, hev1, hE1, hown1, hcons1, hA2, hfr1⟩ :=
    hr c1 later envC0 (fl + nv0 + nc0) hE0 hN0 hA1 hR1
  have hmem : ∀ b, 0 < (nv0 + nc0) b → p1.mem b = p0.mem b := fun b hb =>
    hfr1 b (by simp at hb ⊢; omega)
  refine ⟨⟨.pair p0.value p1.value, p1.mem, p1.next, p0.consumed ++ p1.consumed⟩, envC1,
    nv0 + nv1, nc0 + nc1, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · have h1 : evalExpr sigs
        { mem := p0.mem, next := p0.next, env := c.env, ks := c.ks, result := c.result, defers := c.defers }
        later [] right = some p1 := hev1
    simp [evalExpr, hev0, Owns.refs hown0, h1]
  · rw [hst]; exact hE1
  · rw [hty]
    exact Owns.pair _ _ _ _ nv0 nv1 _
      (Owns.frame hown0 (fun b hb => hmem b (by simp; omega))) hown1 rfl
  · exact OwnsList.append (OwnsList.frame hcons0 (fun b hb => hmem b (by simp; omega))) hcons1
  · refine Acct.congr hA2 ?_
    exact Cnt.ext fun y => by simp <;> omega
  · intro b hb
    rw [hfr1 b (by simp; omega)]
    exact hfr0 b hb

def ArgsSpec (sigs : List Sig) (σ : AState) (es : List Expr) (tys : List Ty) (σ' : AState) : Prop :=
  ∀ (c : Config) (later : List Var) (envC fl : Cnt),
    EnvOK c.mem σ c.env envC → NodupKeys σ → Acct c (envC + fl) → NoRefs c →
    ∃ (vs : List Val) (m : Mem) (n : Nat) (ds : List Val) (envC' nv nc : Cnt),
      evalArgs sigs c later [] es = some (vs, m, n, ds) ∧ EnvOK m σ' c.env envC' ∧
        OwnsTys m tys vs nv ∧ OwnsList m ds nc ∧
        Acct (c.withMN m n) (envC' + fl + nv + nc) ∧ ∀ b, 0 < fl b → m b = c.mem b

theorem args_nil (sigs : List Sig) (σ : AState) : ArgsSpec sigs σ [] [] σ := by
  intro c later envC fl hE hN hA hR
  refine ⟨[], c.mem, c.next, [], envC, 0, 0, by simp [evalArgs], hE, rfl, rfl, ?_, fun b _ => rfl⟩
  simp
  exact hA.congr (Cnt.ext fun a => by simp)

theorem args_cons (sigs : List Sig) (σ : AState) (e : Expr) (es : List Expr) (t : Ty)
    (ts : List Ty) (a : Typed) (σ2 : AState) (hspec : EvalSpec sigs σ e a) (hty : a.ty = t)
    (hrest : ArgsSpec sigs a.state es ts σ2) : ArgsSpec sigs σ (e :: es) (t :: ts) σ2 := by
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
  · refine ⟨nv0, nv1, ?_, hown1, rfl⟩
    rw [← hty]
    exact Owns.frame hown0 (fun b hb => hmem b (by simp; omega))
  · exact OwnsList.append (OwnsList.frame hcons0 (fun b hb => hmem b (by simp; omega))) hcons1
  · refine Acct.congr hA2 ?_
    exact Cnt.ext fun y => by simp <;> omega
  · intro b hb
    rw [hfr1 b (by simp; omega)]
    exact hfr0 b hb

theorem eval_call (sigs : List Sig) (σ : AState) (callee : Nat) (args : List Expr) (sig : Sig)
    (σ' : AState) (tr : Typed) (hsig : sigs[callee]? = some sig) (hres : sig.resultTy = some tr.ty)
    (hlen : args.length = sig.params.length) (hargs : ArgsSpec sigs σ args sig.params σ')
    (hst : tr.state = σ') : EvalSpec sigs σ (.call callee args) tr := by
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
  | view =>
    unfold Sig.resultTy at hres
    simp only [hret] at hres
    obtain ⟨i, hsrc, hpi⟩ := Option.bind_eq_some_iff.mp hres
    obtain ⟨v, nvi, rest, hv, hown, hrest, hsum⟩ := hOT.view i hpi
    refine ⟨⟨v, m, n, ds ++ vs.eraseIdx i⟩, envC', nvi, nc + rest, ?_, ?_, ?_, ?_, ?_, ?_⟩
    · rw [hcall]; simp [callResult, hret, hsrc, hv]
    · rw [hst]; exact hE'
    · exact hown
    · exact OwnsList.append hOL hrest
    · refine hA'.congr ?_
      subst hsum
      exact Cnt.ext fun y => by simp <;> omega
    · exact hfr

theorem eval_variant (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (left right : Ty) (tag : Bool) (payload : Expr) (t tr : Typed)
    (hspec : EvalSpec sigs σ payload t) (hty : t.ty = (if tag then right else left))
    (htr : tr.ty = Ty.enum left right) (hst : tr.state = t.state) :
    EvalSpec sigs σ (.variant left right tag payload) tr := by
  intro c later envC fl hE hN hA hR
  obtain ⟨p, envC0, nv0, nc0, hev, hE0, hown0, hcons0, hA0, hfr0⟩ :=
    hspec c later envC fl hE hN hA hR
  refine ⟨⟨.variant tag p.value, p.mem, p.next, p.consumed⟩, envC0, nv0, nc0, ?_, ?_, ?_,
    hcons0, hA0, hfr0⟩
  · simp [evalExpr, hev]
  · rw [hst]
    exact hE0
  · rw [htr]
    cases tag with
    | false =>
      have ht : t.ty = left := by simpa using hty
      rw [ht] at hown0
      exact Owns.enumLeft left right p.value nv0 hown0
    | true =>
      have ht : t.ty = right := by simpa using hty
      rw [ht] at hown0
      exact Owns.enumRight left right p.value nv0 hown0

end MosaicCore
