import MosaicCore.Proofs.EvalCall
import MosaicCore.Proofs.BorrowArgs

namespace MosaicCore

theorem copy_free_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (p : Place) (tr : Typed) (h : checkExpr sigs σ live held (.copy p) = .ok tr) :
    ∃ info, analyze σ p = .ok info ∧ (∃ i, σ.lookup info.root = some i ∧ i.init = .avail) ∧
      loansConflict σ live held Mode.shared info.locs
        (if info.direct then none else some info.root) = false := by
  unfold checkExpr at h
  simp only [Except.bind_eq_ok', requireAvail_ok, require_ok, requireFree_ok, pure_ok] at h
  obtain ⟨info, ha, _, hav, _, _, _, hfree, _⟩ := h
  exact ⟨info, ha, hav, by simpa using hfree⟩

theorem move_free_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (p : Place) (tr : Typed) (h : checkExpr sigs σ live held (.move p) = .ok tr) :
    ∃ x info, p = .var x ∧ analyze σ p = .ok info ∧
      (∃ i, σ.lookup x = some i ∧ i.init = .avail) ∧
      loansConflict σ live held Mode.exclusive info.locs
        (if info.direct then none else some info.root) = false := by
  unfold checkExpr at h
  simp only [Except.bind_eq_ok', requireAvail_ok, requireFree_ok, wholeVar_ok, pure_ok] at h
  obtain ⟨x, hp, info, ha, _, hav, _, hfree, _⟩ := h
  exact ⟨x, info, hp, ha, hav, by simpa using hfree⟩

theorem leaf_spec (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) (e : Expr)
    (tr : Typed) (hl : e.leaf = true) (h : checkExpr sigs σ live held e = .ok tr) :
    EvalSpec sigs σ e tr := by
  cases e with
  | unit =>
    simp only [checkExpr, pure_ok] at h
    subst h
    exact eval_unit sigs σ _ rfl rfl
  | int k =>
    simp only [checkExpr, pure_ok] at h
    subst h
    exact eval_int sigs σ k _ rfl rfl
  | openResource =>
    simp only [checkExpr, pure_ok] at h
    subst h
    exact eval_open sigs σ _ rfl rfl
  | copy p => exact eval_copy sigs σ live held p tr h
  | move p => exact eval_move sigs σ live held p tr h
  | _ => simp [Expr.leaf] at hl

theorem leaf_eval_held (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (e : Expr) (tr : Typed) (hl : e.leaf = true) (h : checkExpr sigs σ live held e = .ok tr)
    (c : Config) (later : List Var) (envC fl : Cnt) (H : List (Mode × Ref))
    (hE : EnvOK c.mem σ c.env envC) (hN : NodupKeys σ) (hA : Acct c (envC + fl))
    (hR : NoRefs c) (hC : Cover c H held) :
    evalExpr sigs c later H e = evalExpr sigs c later [] e := by
  have hle : ∀ y, envC y ≤ 1 := fun y => by have := hA.le y; simp at this; omega
  cases e with
  | unit => simp [evalExpr]
  | int k => simp [evalExpr]
  | openResource => simp [evalExpr]
  | copy p =>
    have hf : p.flat = true := by simpa [Expr.leaf] using hl
    obtain ⟨info, hinfo, hav, hfree⟩ := copy_free_inv sigs σ live held p tr h
    obtain ⟨hroot, hdirect, _, hlocs⟩ := analyze_flat σ p info hf hinfo
    obtain ⟨a, w, nw, hlook, _, _⟩ := flat_access hE hN hA hf hinfo hav
    rw [hdirect, hlocs] at hfree
    have hno := cover_no_conflict hE hle hC hlook Mode.shared live (by simpa using hfree)
    simp only [evalExpr, accessRef_flat hR hf hlook later H Mode.shared hno,
      accessRef_flat hR hf hlook later [] Mode.shared (conflicts_nil _ _)]
  | move p =>
    obtain ⟨x, info, hp, hinfo, hav, hfree⟩ := move_free_inv sigs σ live held p tr h
    subst hp
    have hf : (Place.var x).flat = true := rfl
    obtain ⟨hroot, hdirect, _, hlocs⟩ := analyze_flat σ _ info hf hinfo
    obtain ⟨a, w, nw, hlook, _, _⟩ := flat_access hE hN hA hf hinfo
      (by rw [hroot]; exact hav)
    rw [hdirect, hlocs] at hfree
    have hno := cover_no_conflict hE hle hC hlook Mode.exclusive live (by simpa using hfree)
    simp only [evalExpr, accessRef_flat hR hf hlook later H Mode.exclusive hno,
      accessRef_flat hR hf hlook later [] Mode.exclusive (conflicts_nil _ _)]
  | _ => simp [Expr.leaf] at hl

def ArgsSpecH (sigs : List Sig) (σ : AState) (es : List Expr) (tys : List Ty) (σ' : AState)
    (held : List Loan) : Prop :=
  ∀ (c : Config) (later : List Var) (envC fl : Cnt) (H : List (Mode × Ref)),
    EnvOK c.mem σ c.env envC → NodupKeys σ → Acct c (envC + fl) → NoRefs c →
    Cover c H held →
    ∃ (vs : List Val) (m : Mem) (n : Nat) (ds : List Val) (envC' nv nc : Cnt),
      evalArgs sigs c later H es = some (vs, m, n, ds) ∧ EnvOK m σ' c.env envC' ∧
        OwnsTysR m tys vs nv ∧ OwnsList m ds nc ∧
        Acct (c.withMN m n) (envC' + fl + nv + nc) ∧ ∀ b, 0 < fl b → m b = c.mem b

theorem args_tailH (sigs : List Sig) :
    ∀ (es : List Expr) (σ : AState) (live : List Var) (held : List Loan) (tys : List Ty)
      (lists : List (List Loan)) (σ' : AState),
      checkArgs sigs σ live held es tys = .ok (lists, σ') → Expr.allTail es = true →
      ArgsSpecH sigs σ es tys σ' held
  | [], σ, live, held, tys, lists, σ', h, _ => by
    rcases args_inv sigs σ live held [] tys lists σ' h with
      ⟨_, rfl, hσ⟩ | ⟨e, es', t, ts', a, lists', σ2, hes, _⟩
    · rw [hσ]
      intro c later envC fl H hE hN hA hR hC
      refine ⟨[], c.mem, c.next, [], envC, 0, 0, by simp [evalArgs], hE, rfl, rfl, ?_,
        fun b _ => rfl⟩
      simp
      exact hA.congr (Cnt.ext fun a => by simp)
    · simp at hes
  | e :: es', σ, live, held, tys, lists, σ', h, hb => by
    rcases args_inv sigs σ live held (e :: es') tys lists σ' h with
      ⟨hes, _⟩ | ⟨e0, es0, t, ts, a, lists', σ2, hes, hts, ha, hty, hr, hσ⟩
    · simp at hes
    · obtain ⟨rfl, rfl⟩ := List.cons.inj hes
      subst hts hσ
      simp only [Expr.allTail, List.all_cons, Bool.and_eq_true, Expr.tailItem,
        Bool.or_eq_true] at hb
      obtain ⟨hitem, hrest⟩ := hb
      have hrest' : Expr.allTail es' = true := hrest
      by_cases hfl : e.flatBorrow = true
      · cases e with
        | borrow mode p =>
          have hpf : p.flat = true := by simpa [Expr.flatBorrow] using hfl
          obtain ⟨info, hinfo, hav, hfree, hst, htys, htye, hloans⟩ :=
            borrow_inv sigs σ _ held mode p a ha
          have ih := args_tailH sigs es' a.state live _ ts lists' σ' hr hrest'
          intro c later envC fl H hE hN hA hR hC
          obtain ⟨r, hev, hlook, hpath, hl⟩ :=
            borrow_item sigs σ _ held mode p a hpf ha c (later ++ Expr.listVars es') envC fl H hE
              hN hA hR hC
          have hC' : Cover c (H ++ (mode.handle r).refs) (unionLoans held a.loans) := by
            intro hh hhm
            simp only [List.mem_append] at hhm
            rcases hhm with hhm | hhm
            · obtain ⟨l, hl', hrest'⟩ := hC hh hhm
              exact ⟨l, mem_unionLoans.mpr (Or.inl hl'), hrest'⟩
            · refine ⟨⟨⟨Root.frame p.root, r.path.map Step.toP⟩, mode⟩, mem_unionLoans.mpr
                (Or.inr (by rw [hl]; simp)), ?_⟩
              cases mode <;> simp [Mode.handle, Val.refs] at hhm <;> subst hhm <;>
                exact ⟨rfl, p.root, rfl, hlook⟩
          rw [hst] at ih
          obtain ⟨vs, m, n, ds, envC', nv, nc, hevs, hE', hot, hol, hA', hfr⟩ :=
            ih c later envC fl _ (hst ▸ hE) (hst ▸ hN) hA hR hC'
          refine ⟨mode.handle r :: vs, m, n, ds, envC', nv, nc, ?_, hE', ?_, hol, hA', hfr⟩
          · have hevs' : evalArgs sigs { c with mem := c.mem, next := c.next } later
                (H ++ (mode.handle r).refs) es' = some (vs, m, n, ds) := hevs
            simp [evalArgs, hev, hevs']
          · refine Or.inr ⟨?_, hot⟩
            cases mode
            · have := htys rfl
              rw [this] at hty
              subst hty
              trivial
            · have := htye rfl
              rw [this] at hty
              subst hty
              trivial
        | _ => simp [Expr.flatBorrow] at hfl
      · have hleaf : e.leaf = true := by
          rcases hitem with h1 | h1
          · exact absurd h1 hfl
          · exact h1
        have ih := args_tailH sigs es' a.state live _ ts lists' σ' hr hrest'
        intro c later envC fl H hE hN hA hR hC
        obtain ⟨p0, envC0, nv0, nc0, hev0, hE0, hown0, hcons0, hA0, hfr0⟩ :=
          leaf_spec sigs σ _ held e a hleaf ha c (later ++ Expr.listVars es') envC fl hE hN hA hR
        have hevH := leaf_eval_held sigs σ _ held e a hleaf ha c (later ++ Expr.listVars es')
          envC fl H hE hN hA hR hC
        rw [hev0] at hevH
        have hN0 := nodup_of_env hE hE0 hN
        let c1 := c.withMN p0.mem p0.next
        have hR1 : NoRefs c1 := NoRefs.of_env (c := c1) hE0 hR.2
        have hA1 : Acct c1 (envC0 + (fl + nv0 + nc0)) :=
          hA0.congr (Cnt.ext fun y => by simp <;> omega)
        have hC1 : Cover c1 H (unionLoans held a.loans) := fun hh hhm => by
          obtain ⟨l, hl', hrest'⟩ := hC hh hhm
          exact ⟨l, mem_unionLoans.mpr (Or.inl hl'), hrest'⟩
        obtain ⟨vs, m, n, ds, envC1, nv1, nc1, hev1, hE1, hown1, hcons1, hA2, hfr1⟩ :=
          ih c1 later envC0 (fl + nv0 + nc0) H hE0 hN0 hA1 hR1 hC1
        have hmem : ∀ b, 0 < (nv0 + nc0) b → m b = p0.mem b := fun b hb =>
          hfr1 b (by simp at hb ⊢; omega)
        refine ⟨p0.value :: vs, m, n, p0.consumed ++ ds, envC1, nv0 + nv1, nc0 + nc1, ?_, hE1,
          ?_, ?_, ?_, ?_⟩
        · have h1 : evalArgs sigs
              { mem := p0.mem, next := p0.next, env := c.env, ks := c.ks, result := c.result, defers := c.defers }
              later H es' = some (vs, m, n, ds) := hev1
          simp [evalArgs, hevH, Owns.refs hown0, h1]
        · refine Or.inl ⟨nv0, nv1, ?_, hown1, rfl⟩
          rw [← hty]
          exact Owns.frame hown0 (fun b hb => hmem b (by simp; omega))
        · exact OwnsList.append (OwnsList.frame hcons0 (fun b hb => hmem b (by simp; omega)))
            hcons1
        · refine Acct.congr hA2 ?_
          exact Cnt.ext fun y => by simp <;> omega
        · intro b hb
          rw [hfr1 b (by simp; omega)]
          exact hfr0 b hb

end MosaicCore
